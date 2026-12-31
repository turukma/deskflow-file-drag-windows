/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Two-Way contributors
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/UpdateManager.h"
#include "gui/dialogs/UpdateDialog.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class UpdateManagerTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void recognizesVersionTags();
  void comparesVersionsByAllNumericParts();
  void selectsPortableAssetAndChecksums();
  void rejectsIncompleteRelease();
  void readsSha256Sums();
  void liveCheckAgainstGitHub();
  void liveDownloadAndPrepare();
  void previewUpdateDialog();
  void restartHelperRunsAfterOldProcessExits();
};

void UpdateManagerTests::recognizesVersionTags()
{
  QCOMPARE(UpdateManager::versionFromTag(QStringLiteral("v1.27.0.41-two-way.3")), QStringLiteral("1.27.0.41"));
  QCOMPARE(UpdateManager::versionFromTag(QStringLiteral("1.27.0.41")), QStringLiteral("1.27.0.41"));
  QVERIFY(UpdateManager::versionFromTag(QStringLiteral("nightly")).isEmpty());
}

void UpdateManagerTests::comparesVersionsByAllNumericParts()
{
  QVERIFY(UpdateManager::isNewerVersion(QStringLiteral("1.27.0.41"), QStringLiteral("1.27.0.40")));
  QVERIFY(UpdateManager::isNewerVersion(QStringLiteral("1.27.0.100"), QStringLiteral("1.27.0.99")));
  QVERIFY(!UpdateManager::isNewerVersion(QStringLiteral("1.27.0.40"), QStringLiteral("1.27.0.40")));
  QVERIFY(!UpdateManager::isNewerVersion(QStringLiteral("1.27.0.40"), QStringLiteral("1.27.0.41")));
  QVERIFY(!UpdateManager::isNewerVersion(QStringLiteral("bad"), QStringLiteral("1.27.0.40")));
}

void UpdateManagerTests::selectsPortableAssetAndChecksums()
{
  const QByteArray json = R"JSON({
    "tag_name": "v1.27.0.41-two-way.3",
    "name": "Deskflow Two-Way 1.27.0.41",
    "html_url": "https://github.com/turukma/deskflow-file-drag-windows/releases/tag/v1.27.0.41-two-way.3",
    "assets": [
      {"name": "Deskflow-TwoWay-1.27.0.41-source.zip", "size": 9000000,
       "browser_download_url": "https://github.com/x/source.zip"},
      {"name": "Deskflow-TwoWay-1.27.0.41-win-x64-portable.zip", "size": 26930000,
       "browser_download_url": "https://github.com/x/Deskflow-TwoWay-1.27.0.41-win-x64-portable.zip"},
      {"name": "SHA256SUMS.txt", "size": 218,
       "browser_download_url": "https://github.com/x/SHA256SUMS.txt"}
    ]
  })JSON";

  UpdateManager::Release release;
  QString error;
  QVERIFY2(UpdateManager::parseLatestRelease(json, &release, &error), qPrintable(error));
  QCOMPARE(release.version, QStringLiteral("1.27.0.41"));
  QCOMPARE(release.portableAssetName, QStringLiteral("Deskflow-TwoWay-1.27.0.41-win-x64-portable.zip"));
  QCOMPARE(release.portableSize, 26930000LL);
  QCOMPARE(release.portableUrl.fileName(), release.portableAssetName);
  QCOMPARE(release.checksumsUrl.fileName(), QStringLiteral("SHA256SUMS.txt"));
}

void UpdateManagerTests::rejectsIncompleteRelease()
{
  const QByteArray json = R"JSON({
    "tag_name": "v1.27.0.41-two-way.3",
    "assets": [
      {"name": "Deskflow-TwoWay-1.27.0.41-win-x64-portable.zip", "size": 1,
       "browser_download_url": "https://github.com/x/Deskflow-TwoWay-1.27.0.41-win-x64-portable.zip"}
    ]
  })JSON";

  UpdateManager::Release release;
  QString error;
  QVERIFY(!UpdateManager::parseLatestRelease(json, &release, &error));
  QVERIFY(error.contains(QStringLiteral("SHA256SUMS.txt")));
}

void UpdateManagerTests::readsSha256Sums()
{
  const auto hash = QString(64, QLatin1Char('a')).toUpper();
  const auto other = QString(64, QLatin1Char('b'));
  const auto sums =
      QStringLiteral(
          "%1  Deskflow-TwoWay-1.27.0.41-source.zip\r\n%2 *Deskflow-TwoWay-1.27.0.41-win-x64-portable.zip\r\n"
      )
          .arg(other, hash);
  QCOMPARE(
      UpdateManager::checksumForFile(sums, QStringLiteral("Deskflow-TwoWay-1.27.0.41-win-x64-portable.zip")),
      hash.toLower()
  );
  QVERIFY(UpdateManager::checksumForFile(sums, QStringLiteral("missing.zip")).isEmpty());
}

void UpdateManagerTests::liveCheckAgainstGitHub()
{
  if (qEnvironmentVariableIsEmpty("DESKFLOW_LIVE_UPDATE_TEST"))
    QSKIP("Set DESKFLOW_LIVE_UPDATE_TEST=1 to check the real GitHub API");

  UpdateManager manager;
  QSignalSpy stateSpy(&manager, &UpdateManager::stateChanged);
  manager.checkForUpdates();
  QTRY_VERIFY_WITH_TIMEOUT(stateSpy.count() > 0 && !manager.isBusy(), 30000);
  QVERIFY2(
      manager.state() == UpdateManager::State::UpToDate || manager.state() == UpdateManager::State::Available,
      qPrintable(manager.errorString())
  );
}

void UpdateManagerTests::liveDownloadAndPrepare()
{
  if (qEnvironmentVariableIsEmpty("DESKFLOW_LIVE_UPDATE_DOWNLOAD_TEST"))
    QSKIP("Set DESKFLOW_LIVE_UPDATE_DOWNLOAD_TEST=1 to download, verify and extract the real release");

  UpdateManager manager(nullptr, QStringLiteral("1.27.0.30"));
  manager.checkForUpdates();
  QTRY_VERIFY_WITH_TIMEOUT(manager.state() == UpdateManager::State::Available, 30000);
  QVERIFY2(manager.state() == UpdateManager::State::Available, qPrintable(manager.errorString()));

  manager.startDownload();
  QTRY_VERIFY_WITH_TIMEOUT(
      manager.state() == UpdateManager::State::ReadyToInstall ||
          manager.state() == UpdateManager::State::DownloadFailed,
      180000
  );
  QVERIFY2(manager.state() == UpdateManager::State::ReadyToInstall, qPrintable(manager.errorString()));
  QVERIFY(QFileInfo::exists(manager.readyExecutable()));
  QVERIFY(QFileInfo::exists(QDir(manager.readyDirectory()).filePath(QStringLiteral("deskflow-core.exe"))));

  const auto readyDirectory = manager.readyDirectory();
  QVERIFY(QDir(readyDirectory).removeRecursively());
  const auto updaterTempDir =
      QDir(QDir::tempPath())
          .filePath(QStringLiteral("DeskflowTwoWayUpdate-%1").arg(QCoreApplication::applicationPid()));
  QDir(updaterTempDir).removeRecursively();
}

void UpdateManagerTests::previewUpdateDialog()
{
  const auto previewDir = qEnvironmentVariable("DESKFLOW_PREVIEW_DIR");
  if (previewDir.isEmpty())
    QSKIP("Set DESKFLOW_PREVIEW_DIR to render the update dialog");

  UpdateManager manager(nullptr, QStringLiteral("1.27.0.30"));
  manager.checkForUpdates();
  QTRY_VERIFY_WITH_TIMEOUT(manager.state() == UpdateManager::State::Available, 30000);
  QVERIFY2(manager.state() == UpdateManager::State::Available, qPrintable(manager.errorString()));

  UpdateDialog dialog(&manager);
  dialog.show();
  QTest::qWait(50);
  QVERIFY(dialog.grab().save(QDir(previewDir).filePath(QStringLiteral("update-available.png"))));
}

void UpdateManagerTests::restartHelperRunsAfterOldProcessExits()
{
  if (qEnvironmentVariableIsEmpty("DESKFLOW_LIVE_UPDATE_HELPER_TEST"))
    QSKIP("Set DESKFLOW_LIVE_UPDATE_HELPER_TEST=1 to exercise the PowerShell restart helper");

  QTemporaryDir tempDir;
  QVERIFY(tempDir.isValid());
  const auto scriptPath = tempDir.filePath(QStringLiteral("restart-update.ps1"));
  QFile scriptFile(scriptPath);
  QVERIFY(scriptFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
  scriptFile.write(UpdateManager::restartHelperScript().toUtf8());
  scriptFile.close();

  const auto replacementProgram =
      QDir(QDir::cleanPath(qEnvironmentVariable("SystemRoot") + QStringLiteral("/System32/where.exe"))).absolutePath();
  QVERIFY(QFileInfo::exists(replacementProgram));

  QProcess oldProcess;
  oldProcess.start(
      QStringLiteral("powershell.exe"),
      {QStringLiteral("-NoProfile"), QStringLiteral("-Command"), QStringLiteral("Start-Sleep -Seconds 2")}
  );
  QVERIFY(oldProcess.waitForStarted());

  QProcess helper;
  helper.start(
      QStringLiteral("powershell.exe"),
      {QStringLiteral("-NoLogo"), QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"),
       QStringLiteral("Bypass"), QStringLiteral("-WindowStyle"), QStringLiteral("Hidden"), QStringLiteral("-File"),
       scriptPath, QStringLiteral("-OldPid"), QString::number(oldProcess.processId()), QStringLiteral("-OldCore"),
       QDir::toNativeSeparators(tempDir.filePath(QStringLiteral("no-such-core.exe"))), QStringLiteral("-NewExe"),
       QDir::toNativeSeparators(replacementProgram)}
  );
  QVERIFY(helper.waitForStarted());
  QTest::qWait(300);
  QCOMPARE(helper.state(), QProcess::Running);
  QTRY_COMPARE_WITH_TIMEOUT(helper.state(), QProcess::NotRunning, 15000);
  QCOMPARE(helper.exitCode(), 0);
}

QTEST_MAIN(UpdateManagerTests)
#include "UpdateManagerTests.moc"
