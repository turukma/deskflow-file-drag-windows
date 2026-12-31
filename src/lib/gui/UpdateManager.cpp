/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Two-Way contributors
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "UpdateManager.h"

#include "common/VersionInfo.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QVersionNumber>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

constexpr auto kLatestReleaseUrl = "https://api.github.com/repos/turukma/deskflow-file-drag-windows/releases/latest";
constexpr auto kChecksumsFileName = "SHA256SUMS.txt";
constexpr int kCheckTimeoutMs = 20000;
constexpr int kDownloadTimeoutMs = 180000;

void configureGitHubRequest(QNetworkRequest &request, const QByteArray &accept)
{
  request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("DeskflowTwoWayUpdater/%1").arg(kVersion));
  request.setRawHeader("Accept", accept);
  request.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
}

QString networkFailureText(QNetworkReply *reply)
{
  const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (status > 0)
    return QStringLiteral("GitHub вернул HTTP %1: %2").arg(status).arg(reply->errorString());
  return reply->errorString();
}

} // namespace

UpdateManager::UpdateManager(QObject *parent, const QString &currentVersion)
    : QObject(parent),
      m_network{new QNetworkAccessManager(this)},
      m_currentVersion(currentVersion.isEmpty() ? QString::fromLatin1(kVersion) : currentVersion)
{
}

bool UpdateManager::isBusy() const
{
  return m_state == State::Checking || m_state == State::Downloading || m_state == State::Verifying ||
         m_state == State::Extracting;
}

void UpdateManager::setState(State state, const QString &errorString)
{
  if (m_state == state && m_error == errorString)
    return;
  m_state = state;
  m_error = errorString;
  Q_EMIT stateChanged();
}

QString UpdateManager::versionFromTag(const QString &tagName)
{
  static const auto re = QRegularExpression(QStringLiteral("^[vV]?(\\d+(?:\\.\\d+){1,3})(?:$|[-+])"));
  const auto match = re.match(tagName.trimmed());
  return match.hasMatch() ? match.captured(1) : QString();
}

bool UpdateManager::isNewerVersion(const QString &candidate, const QString &current)
{
  qsizetype candidatePos = 0;
  qsizetype currentPos = 0;
  const auto candidateVersion = QVersionNumber::fromString(candidate, &candidatePos);
  const auto currentVersion = QVersionNumber::fromString(current, &currentPos);
  if (candidatePos != candidate.size() || currentPos != current.size() || candidateVersion.isNull() ||
      currentVersion.isNull())
    return false;
  return QVersionNumber::compare(candidateVersion, currentVersion) > 0;
}

QString UpdateManager::checksumForFile(const QString &sumsText, const QString &fileName)
{
  static const auto lineRe = QRegularExpression(QStringLiteral("^\\s*([0-9a-fA-F]{64})\\s+\\*?(.+?)\\s*$"));
  for (const auto &line : sumsText.split(QRegularExpression(QStringLiteral("\\r?\\n")))) {
    const auto match = lineRe.match(line);
    if (match.hasMatch() && match.captured(2).compare(fileName, Qt::CaseInsensitive) == 0)
      return match.captured(1).toLower();
  }
  return {};
}

bool UpdateManager::parseLatestRelease(const QByteArray &json, Release *release, QString *errorString)
{
  const auto fail = [errorString](const QString &message) {
    if (errorString != nullptr)
      *errorString = message;
    return false;
  };

  if (release == nullptr)
    return fail(QStringLiteral("Не передано место для описания релиза."));

  QJsonParseError parseError{};
  const auto document = QJsonDocument::fromJson(json, &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject())
    return fail(QStringLiteral("GitHub вернул неверный JSON: %1").arg(parseError.errorString()));

  const auto root = document.object();
  Release parsed;
  parsed.tagName = root.value(QStringLiteral("tag_name")).toString();
  parsed.version = versionFromTag(parsed.tagName);
  if (parsed.version.isEmpty())
    return fail(QStringLiteral("Не удалось определить версию из тега «%1».").arg(parsed.tagName));

  parsed.title = root.value(QStringLiteral("name")).toString();
  parsed.htmlUrl = root.value(QStringLiteral("html_url")).toString();

  for (const auto &assetValue : root.value(QStringLiteral("assets")).toArray()) {
    const auto asset = assetValue.toObject();
    const auto name = asset.value(QStringLiteral("name")).toString();
    const auto urlString = asset.value(QStringLiteral("browser_download_url")).toString();
    if (name.isEmpty() || QFileInfo(name).fileName() != name)
      continue;

    if (name.compare(QLatin1String(kChecksumsFileName), Qt::CaseInsensitive) == 0) {
      parsed.checksumsUrl = QUrl(urlString);
    } else if (name.endsWith(QStringLiteral("win-x64-portable.zip"), Qt::CaseInsensitive)) {
      parsed.portableAssetName = name;
      parsed.portableUrl = QUrl(urlString);
      parsed.portableSize = static_cast<qint64>(asset.value(QStringLiteral("size")).toDouble());
    }
  }

  if (parsed.portableAssetName.isEmpty() || !parsed.portableUrl.isValid())
    return fail(QStringLiteral("В последнем релизе не найден portable ZIP для Windows x64."));
  if (parsed.checksumsUrl.isEmpty() || !parsed.checksumsUrl.isValid())
    return fail(QStringLiteral("В последнем релизе не найден %1.").arg(QLatin1String(kChecksumsFileName)));
  if (parsed.portableUrl.scheme() != QStringLiteral("https") || parsed.checksumsUrl.scheme() != QStringLiteral("https"))
    return fail(QStringLiteral("Ссылки на файлы обновления должны использовать HTTPS."));

  *release = parsed;
  return true;
}

void UpdateManager::checkForUpdates()
{
  if (isBusy() || m_state == State::Available || m_state == State::ReadyToInstall) {
    Q_EMIT stateChanged();
    return;
  }

  if (m_checkReply != nullptr) {
    m_checkReply->abort();
    m_checkReply.clear();
  }

  m_release = {};
  m_error.clear();
  setState(State::Checking);

  QNetworkRequest request(QUrl(QString::fromLatin1(kLatestReleaseUrl)));
  configureGitHubRequest(request, "application/vnd.github+json");
  request.setTransferTimeout(kCheckTimeoutMs);
  m_checkReply = m_network->get(request);
  auto *reply = m_checkReply.data();
  connect(reply, &QNetworkReply::finished, this, [this, reply] { finishCheck(reply); });
}

void UpdateManager::finishCheck(QNetworkReply *reply)
{
  if (reply != m_checkReply)
    return;
  m_checkReply.clear();

  const auto networkError = reply->error();
  const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const auto payload = reply->readAll();
  const auto errorText = networkFailureText(reply);
  qInfo(
      "update check API finished: error=%d status=%d bytes=%lld", int(networkError), status, qlonglong(payload.size())
  );
  reply->deleteLater();

  if (networkError != QNetworkReply::NoError) {
    startHtmlFallbackCheck(QStringLiteral("GitHub API: %1").arg(errorText));
    return;
  }
  if (status != 200) {
    startHtmlFallbackCheck(QStringLiteral("GitHub API вернул HTTP %1.").arg(status));
    return;
  }

  QString parseError;
  Release release;
  if (!parseLatestRelease(payload, &release, &parseError)) {
    startHtmlFallbackCheck(parseError);
    return;
  }

  applyLatestRelease(release);
}

void UpdateManager::applyLatestRelease(const Release &release)
{
  m_release = release;
  if (isNewerVersion(m_release.version, m_currentVersion)) {
    setState(State::Available);
    Q_EMIT updateAvailable(m_release.version);
  } else {
    setState(State::UpToDate);
  }
}

void UpdateManager::startHtmlFallbackCheck(const QString &apiError)
{
  qInfo("update check: starting HTML fallback (%s)", qPrintable(apiError));
  m_fallbackReason = apiError;
  QNetworkRequest request(QUrl(QStringLiteral("https://github.com/turukma/deskflow-file-drag-windows/releases/latest"))
  );
  configureGitHubRequest(request, "text/html,application/xhtml+xml");
  request.setTransferTimeout(kCheckTimeoutMs);
  m_checkReply = m_network->get(request);
  auto *reply = m_checkReply.data();
  connect(reply, &QNetworkReply::finished, this, [this, reply] { finishHtmlFallbackCheck(reply); });
}

void UpdateManager::finishHtmlFallbackCheck(QNetworkReply *reply)
{
  if (reply != m_checkReply)
    return;
  m_checkReply.clear();

  const auto networkError = reply->error();
  const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const auto payload = reply->readAll();
  const auto finalUrl = reply->url();
  const auto errorText = networkFailureText(reply);
  qInfo(
      "update check HTML finished: error=%d status=%d bytes=%lld", int(networkError), status, qlonglong(payload.size())
  );
  reply->deleteLater();

  if (networkError != QNetworkReply::NoError || status != 200) {
    setState(
        State::CheckFailed, QStringLiteral("Не удалось проверить обновления: %1. Резервный запрос к GitHub: %2")
                                .arg(m_fallbackReason, errorText)
    );
    return;
  }

  QString tag;
  const auto marker = QStringLiteral("/releases/tag/");
  const auto path = finalUrl.path();
  const auto markerIndex = path.indexOf(marker);
  if (markerIndex >= 0)
    tag = QUrl::fromPercentEncoding(path.mid(markerIndex + marker.size()).toUtf8());
  if (tag.isEmpty()) {
    static const auto tagRe = QRegularExpression(QStringLiteral("/releases/tag/([^\"'?#<>/]+)"));
    const auto match = tagRe.match(QString::fromUtf8(payload));
    if (match.hasMatch())
      tag = match.captured(1);
  }

  const auto version = versionFromTag(tag);
  if (tag.isEmpty() || version.isEmpty()) {
    setState(
        State::CheckFailed, QStringLiteral("Не удалось определить последнюю версию с GitHub: %1").arg(m_fallbackReason)
    );
    return;
  }

  Release release;
  release.tagName = tag;
  release.version = version;
  release.title = QStringLiteral("Deskflow Two-Way %1").arg(version);
  release.htmlUrl = QStringLiteral("https://github.com/turukma/deskflow-file-drag-windows/releases/tag/%1").arg(tag);
  release.portableAssetName = QStringLiteral("Deskflow-TwoWay-%1-win-x64-portable.zip").arg(version);
  const auto assetBase =
      QStringLiteral("https://github.com/turukma/deskflow-file-drag-windows/releases/download/%1/").arg(tag);
  release.portableUrl = QUrl(assetBase + release.portableAssetName);
  release.checksumsUrl = QUrl(assetBase + QLatin1String(kChecksumsFileName));
  applyLatestRelease(release);
}

void UpdateManager::startDownload()
{
  if (m_state != State::Available && m_state != State::DownloadFailed)
    return;

  m_error.clear();
  m_expectedChecksum.clear();
  m_checksumData.clear();

  m_workDir = QDir(QDir::tempPath())
                  .filePath(QStringLiteral("DeskflowTwoWayUpdate-%1").arg(QCoreApplication::applicationPid()));
  removeOwnedDirectory(m_workDir);
  removeOwnedDirectory(extractRoot());
  if (!QDir().mkpath(m_workDir)) {
    failDownload(QStringLiteral("Не удалось создать временную папку для обновления: %1").arg(m_workDir));
    return;
  }

  setState(State::Downloading);
  QNetworkRequest request(m_release.checksumsUrl);
  configureGitHubRequest(request, "text/plain, application/octet-stream");
  request.setTransferTimeout(kCheckTimeoutMs);
  m_checksumReply = m_network->get(request);
  auto *reply = m_checksumReply.data();
  connect(reply, &QNetworkReply::finished, this, [this, reply] { finishChecksumRequest(reply); });
}

void UpdateManager::finishChecksumRequest(QNetworkReply *reply)
{
  if (reply != m_checksumReply)
    return;
  m_checksumReply.clear();

  const auto networkError = reply->error();
  const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const auto payload = reply->readAll();
  const auto errorText = networkFailureText(reply);
  reply->deleteLater();

  if (networkError != QNetworkReply::NoError || status != 200) {
    failDownload(QStringLiteral("Не удалось получить SHA256SUMS.txt: %1").arg(errorText));
    return;
  }

  m_checksumData = payload;
  m_expectedChecksum = checksumForFile(QString::fromUtf8(m_checksumData), m_release.portableAssetName);
  if (m_expectedChecksum.size() != 64) {
    failDownload(QStringLiteral("В SHA256SUMS.txt нет контрольной суммы для %1. Обновление отменено.")
                     .arg(m_release.portableAssetName));
    return;
  }

  startArchiveDownload();
}

void UpdateManager::startArchiveDownload()
{
  m_zipPath = QDir(m_workDir).filePath(m_release.portableAssetName);
  m_downloadFile = new QFile(m_zipPath, this);
  if (!m_downloadFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    const auto message = m_downloadFile->errorString();
    m_downloadFile->deleteLater();
    m_downloadFile = nullptr;
    failDownload(QStringLiteral("Не удалось открыть файл обновления для записи: %1").arg(message));
    return;
  }

  QNetworkRequest request(m_release.portableUrl);
  configureGitHubRequest(request, "application/octet-stream");
  request.setTransferTimeout(kDownloadTimeoutMs);
  m_downloadReply = m_network->get(request);
  auto *reply = m_downloadReply.data();

  connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
    if (reply != m_downloadReply || m_downloadFile == nullptr)
      return;
    m_downloadFile->write(reply->readAll());
  });
  connect(reply, &QNetworkReply::downloadProgress, this, [this, reply](qint64 received, qint64 total) {
    if (reply != m_downloadReply)
      return;
    if (total <= 0)
      total = m_release.portableSize;
    Q_EMIT downloadProgress(received, total);
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply] { finishArchiveDownload(reply); });
}

void UpdateManager::finishArchiveDownload(QNetworkReply *reply)
{
  if (reply != m_downloadReply)
    return;
  m_downloadReply.clear();

  const auto networkError = reply->error();
  const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const auto errorText = networkFailureText(reply);

  if (m_downloadFile != nullptr) {
    if (reply->isOpen())
      m_downloadFile->write(reply->readAll());
    m_downloadFile->flush();
    const auto fileError = m_downloadFile->error();
    const auto fileErrorText = m_downloadFile->errorString();
    m_downloadFile->close();
    m_downloadFile->deleteLater();
    m_downloadFile = nullptr;
    reply->deleteLater();
    if (fileError != QFileDevice::NoError) {
      failDownload(QStringLiteral("Ошибка записи скачанного обновления: %1").arg(fileErrorText));
      return;
    }
  } else {
    reply->deleteLater();
  }

  if (networkError != QNetworkReply::NoError || status != 200) {
    failDownload(QStringLiteral("Не удалось скачать обновление: %1").arg(errorText));
    return;
  }

  const QFileInfo archive(m_zipPath);
  if (!archive.isFile() || archive.size() == 0) {
    failDownload(QStringLiteral("Скачанный архив обновления пуст."));
    return;
  }
  if (m_release.portableSize > 0 && archive.size() != m_release.portableSize) {
    failDownload(QStringLiteral("Размер скачанного архива не совпал с размером релиза (%1 вместо %2 байт).")
                     .arg(archive.size())
                     .arg(m_release.portableSize));
    return;
  }

  setState(State::Verifying);
  QString verifyError;
  if (!verifyArchive(&verifyError)) {
    failDownload(verifyError);
    return;
  }

  startExtraction();
}

bool UpdateManager::verifyArchive(QString *errorString) const
{
  QFile file(m_zipPath);
  if (!file.open(QIODevice::ReadOnly)) {
    if (errorString != nullptr)
      *errorString = QStringLiteral("Не удалось открыть скачанный архив: %1").arg(file.errorString());
    return false;
  }

  QCryptographicHash hash(QCryptographicHash::Sha256);
  if (!hash.addData(&file)) {
    if (errorString != nullptr)
      *errorString = QStringLiteral("Не удалось рассчитать SHA-256 архива: %1").arg(file.errorString());
    return false;
  }

  const auto actual = QString::fromLatin1(hash.result().toHex());
  if (actual.compare(m_expectedChecksum, Qt::CaseInsensitive) != 0) {
    if (errorString != nullptr) {
      *errorString =
          QStringLiteral("SHA-256 скачанного архива не совпал с SHA256SUMS.txt. Обновление отменено, файл удалён.");
    }
    return false;
  }
  return true;
}

QString UpdateManager::extractRoot() const
{
  return QDir(QFileInfo(QCoreApplication::applicationDirPath()).absolutePath())
      .filePath(QStringLiteral(".deskflow-update-%1").arg(QCoreApplication::applicationPid()));
}

void UpdateManager::removeOwnedDirectory(const QString &path)
{
  if (path.isEmpty())
    return;
  const auto clean = QDir::cleanPath(path);
  const auto leaf = QFileInfo(clean).fileName();
  if (!leaf.startsWith(QStringLiteral("DeskflowTwoWayUpdate-")) &&
      !leaf.startsWith(QStringLiteral(".deskflow-update-"))) {
    return;
  }
  QDir(clean).removeRecursively();
}

void UpdateManager::startExtraction()
{
  removeOwnedDirectory(extractRoot());
  if (!QDir().mkpath(extractRoot())) {
    failDownload(QStringLiteral(
        "Не удалось создать папку для распаковки обновления рядом с программой. Проверьте права на запись."
    ));
    return;
  }

  auto tar = QStandardPaths::findExecutable(QStringLiteral("tar.exe"));
  if (tar.isEmpty())
    tar = QStandardPaths::findExecutable(QStringLiteral("tar"));
  if (tar.isEmpty()) {
    failDownload(QStringLiteral("Не найден tar.exe; распаковать обновление невозможно."));
    return;
  }

  setState(State::Extracting);
  m_extractProcess = new QProcess(this);
#ifdef Q_OS_WIN
  m_extractProcess->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *arguments) {
    arguments->flags |= CREATE_NO_WINDOW;
  });
#endif
  connect(
      m_extractProcess, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
      [this](int exitCode, QProcess::ExitStatus exitStatus) { finishExtraction(exitCode, exitStatus); }
  );
  connect(m_extractProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError processError) {
    if (processError != QProcess::FailedToStart)
      return;
    if (m_extractProcess != nullptr) {
      m_extractProcess->deleteLater();
      m_extractProcess = nullptr;
    }
    failDownload(QStringLiteral("Не удалось запустить tar.exe для распаковки обновления."));
  });
  m_extractProcess->start(tar, {QStringLiteral("-xf"), m_zipPath, QStringLiteral("-C"), extractRoot()});
}

void UpdateManager::finishExtraction(int exitCode, int exitStatus)
{
  auto *process = m_extractProcess;
  if (process == nullptr)
    return;
  m_extractProcess = nullptr;

  const auto standardError = QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
  process->deleteLater();
  if (exitStatus != QProcess::NormalExit || exitCode != 0) {
    failDownload(QStringLiteral("Не удалось распаковать архив обновления%1%2")
                     .arg(standardError.isEmpty() ? QStringLiteral(".") : QStringLiteral(": "))
                     .arg(standardError));
    return;
  }

  const QDir extraction(extractRoot());
  const auto roots = extraction.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
  if (roots.size() != 1) {
    failDownload(QStringLiteral("Архив обновления имеет неожиданную структуру: найдено папок верхнего уровня: %1.")
                     .arg(roots.size()));
    return;
  }

  const auto source = extraction.filePath(roots.first());
  const auto parent = QFileInfo(QCoreApplication::applicationDirPath()).absolutePath();
  QString destination = QDir(parent).filePath(roots.first());
  for (int suffix = 2; QFileInfo::exists(destination); ++suffix)
    destination = QDir(parent).filePath(QStringLiteral("%1-%2").arg(roots.first()).arg(suffix));

  if (!QDir().rename(source, destination)) {
    failDownload(QStringLiteral("Не удалось перенести распакованное обновление в папку %1.").arg(destination));
    return;
  }
  QDir().rmdir(extractRoot());

  const auto executable = QDir(destination).filePath(QStringLiteral("deskflow.exe"));
  const auto core = QDir(destination).filePath(QStringLiteral("deskflow-core.exe"));
  if (!QFileInfo::exists(executable) || !QFileInfo::exists(core)) {
    QDir(destination).removeRecursively();
    failDownload(QStringLiteral("В распакованном обновлении нет deskflow.exe или deskflow-core.exe."));
    return;
  }

  m_readyDirectory = destination;
  m_readyExecutable = executable;
  setState(State::ReadyToInstall);
}

void UpdateManager::failDownload(const QString &errorString)
{
  if (!m_zipPath.isEmpty())
    QFile::remove(m_zipPath);
  removeOwnedDirectory(extractRoot());
  if (m_downloadFile != nullptr) {
    m_downloadFile->close();
    m_downloadFile->deleteLater();
    m_downloadFile = nullptr;
  }
  setState(State::DownloadFailed, errorString);
}

QString UpdateManager::restartHelperScript()
{
  return QStringLiteral(R"PS(
param(
    [int]$OldPid,
    [string]$OldCore,
    [string]$NewExe
)
$OldCore = [System.IO.Path]::GetFullPath($OldCore)
$NewExe = [System.IO.Path]::GetFullPath($NewExe)
$log = Join-Path $env:TEMP 'DeskflowTwoWayUpdate.log'
try {
    Add-Content -LiteralPath $log -Value ("{0} helper started OldPid={1}" -f (Get-Date -Format o), $OldPid)
    $deadline = (Get-Date).AddSeconds(25)
    $cores = @()
    while ((Get-Date) -lt $deadline) {
        $old = Get-Process -Id $OldPid -ErrorAction SilentlyContinue
        $cores = @(Get-Process -Name 'deskflow-core' -ErrorAction SilentlyContinue | Where-Object {
            try { $_.Path -and [string]::Equals($_.Path, $OldCore, [System.StringComparison]::OrdinalIgnoreCase) } catch { $false }
        })
        if (-not $old -and $cores.Count -eq 0) { break }
        Start-Sleep -Milliseconds 250
    }
    if (Get-Process -Id $OldPid -ErrorAction SilentlyContinue) {
        Add-Content -LiteralPath $log -Value ("{0} old GUI did not exit" -f (Get-Date -Format o))
        exit 1
    }
    Add-Content -LiteralPath $log -Value ("{0} old GUI has exited" -f (Get-Date -Format o))
    if ($cores.Count -gt 0) {
        $cores | ForEach-Object { try { Stop-Process -Id $_.Id -Force -ErrorAction SilentlyContinue } catch {} }
        Start-Sleep -Milliseconds 500
    }
    Start-Sleep -Milliseconds 400
    Start-Process -FilePath $NewExe -WorkingDirectory ([System.IO.Path]::GetDirectoryName($NewExe))
    Add-Content -LiteralPath $log -Value ("{0} started {1}" -f (Get-Date -Format o), $NewExe)
} catch {
    $where = ""
    if ($_.InvocationInfo) { $where = $_.InvocationInfo.PositionMessage }
    Add-Content -LiteralPath $log -Value ("{0} error {1} {2}" -f (Get-Date -Format o), $_.Exception.Message, $where)
    exit 1
}
)PS");
}

bool UpdateManager::launchRestartHelper(QString *errorString)
{
  if (m_state != State::ReadyToInstall || !QFileInfo::exists(m_readyExecutable) ||
      !QFileInfo::exists(m_readyDirectory)) {
    if (errorString != nullptr)
      *errorString = QStringLiteral("Обновление ещё не готово к установке.");
    return false;
  }

  QDir().mkpath(m_workDir);
  const auto scriptPath = QDir(m_workDir).filePath(QStringLiteral("restart-update.ps1"));
  QFile scriptFile(scriptPath);
  if (!scriptFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    if (errorString != nullptr)
      *errorString = QStringLiteral("Не удалось создать скрипт перезапуска: %1").arg(scriptFile.errorString());
    return false;
  }

  const auto script = restartHelperScript().toUtf8();
  if (scriptFile.write(script) != script.size()) {
    if (errorString != nullptr)
      *errorString = QStringLiteral("Не удалось записать скрипт перезапуска.");
    return false;
  }
  scriptFile.close();

  const QStringList arguments{
      QStringLiteral("-NoLogo"),
      QStringLiteral("-NoProfile"),
      QStringLiteral("-ExecutionPolicy"),
      QStringLiteral("Bypass"),
      QStringLiteral("-WindowStyle"),
      QStringLiteral("Hidden"),
      QStringLiteral("-File"),
      scriptPath,
      QStringLiteral("-OldPid"),
      QString::number(QCoreApplication::applicationPid()),
      QStringLiteral("-OldCore"),
      QDir::toNativeSeparators(
          QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("deskflow-core.exe"))
      ),
      QStringLiteral("-NewExe"),
      QDir::toNativeSeparators(m_readyExecutable)
  };

  if (!QProcess::startDetached(QStringLiteral("powershell.exe"), arguments, m_readyDirectory)) {
    if (errorString != nullptr)
      *errorString = QStringLiteral("Не удалось запустить помощник перезапуска (powershell.exe).");
    return false;
  }
  return true;
}
