/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/MSWindowsFileTransferManager.h"

#include "base/Log.h"
#include "deskflow/FileDragCodec.h"
#include "deskflow/FileDragSender.h"
#include "deskflow/FileDragStaging.h"
#include "deskflow/FileTransferPipe.h"
#include "deskflow/ipc/CoreIpc.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <filesystem>
#include <random>
#include <string>
#include <thread>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#undef SendMessage
#endif

using namespace deskflow::filedrag;
namespace fs = std::filesystem;

namespace {

enum class Phase : uint8_t
{
  Queued,
  Preparing,
  WaitingAccept,
  Accepted,
  Transferring,
  Committing,
  Ready,
  Completed,
  Failed,
  Cancelled,
  Interrupted,
};

const char *phaseName(Phase phase)
{
  switch (phase) {
    using enum Phase;
  case Queued:
    return "queued";
  case Preparing:
    return "preparing";
  case WaitingAccept:
  case Accepted:
    return "waitingAccept";
  case Transferring:
    return "transferring";
  case Committing:
    return "committing";
  case Ready:
    return "ready";
  case Completed:
    return "completed";
  case Failed:
    return "failed";
  case Cancelled:
    return "cancelled";
  case Interrupted:
    return "interrupted";
  default:
    return "failed";
  }
}

bool isTerminal(Phase phase)
{
  return phase == Phase::Completed || phase == Phase::Failed || phase == Phase::Cancelled ||
         phase == Phase::Interrupted;
}

bool isCancelable(Phase phase)
{
  return !isTerminal(phase) && phase != Phase::Ready;
}

QString reasonText(CancelReason reason)
{
  switch (reason) {
    using enum CancelReason;
  case User:
    return QStringLiteral("Отменено пользователем");
  case Escape:
    return QStringLiteral("Отменено клавишей Escape");
  case CursorReturned:
    return QStringLiteral("Курсор вернулся");
  case ConnectionLost:
    return QStringLiteral("Соединение со вторым ПК потеряно");
  case NoSpace:
    return QStringLiteral("Недостаточно места на диске");
  case ReadFailed:
    return QStringLiteral("Не удалось прочитать исходный файл");
  case WriteFailed:
    return QStringLiteral("Не удалось записать файл");
  case Invalid:
    return QStringLiteral("Некорректные данные передачи");
  case DropFailed:
    return QStringLiteral("Не удалось сохранить файлы");
  case Timeout:
    return QStringLiteral("Истекло время ожидания");
  case Busy:
    return QStringLiteral("Второй ПК занят другой передачей");
  case Unsupported:
    return QStringLiteral("Второй ПК не поддерживает эту операцию");
  case Unknown:
  default:
    return QStringLiteral("Неизвестная ошибка");
  }
}

QString utf8Path(const fs::path &path)
{
  const auto value = path.u8string();
  return QString::fromUtf8(reinterpret_cast<const char *>(value.data()), static_cast<qsizetype>(value.size()));
}

#ifdef Q_OS_WIN
bool putClipboardBytes(UINT format, const void *bytes, size_t size)
{
  if (format == 0 || bytes == nullptr || size == 0) {
    return false;
  }
  HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
  if (memory == nullptr) {
    return false;
  }
  void *destination = GlobalLock(memory);
  if (destination == nullptr) {
    GlobalFree(memory);
    return false;
  }
  memcpy(destination, bytes, size);
  GlobalUnlock(memory);
  if (SetClipboardData(format, memory) == nullptr) {
    GlobalFree(memory);
    return false;
  }
  return true;
}

bool openClipboardWithRetry(HWND owner)
{
  for (int attempt = 0; attempt < 20; ++attempt) {
    if (OpenClipboard(owner)) {
      return true;
    }
    Sleep(10);
  }
  return false;
}

//! Put a complete local file list on the clipboard. Only called for finished staging items.
bool publishClipboardDrop(HWND window, const std::vector<fs::path> &paths)
{
  if (paths.empty()) {
    return false;
  }
  std::wstring names;
  for (const auto &path : paths) {
    names += path.wstring();
    names.push_back(L'\0');
  }
  names.push_back(L'\0');
  const size_t payload = sizeof(DROPFILES) + names.size() * sizeof(wchar_t);
  if (payload < sizeof(DROPFILES)) {
    return false;
  }
  HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, payload);
  if (memory == nullptr) {
    return false;
  }
  auto *header = static_cast<DROPFILES *>(GlobalLock(memory));
  if (header == nullptr) {
    GlobalFree(memory);
    return false;
  }
  ZeroMemory(header, sizeof(DROPFILES));
  header->pFiles = sizeof(DROPFILES);
  header->fWide = TRUE;
  memcpy(reinterpret_cast<BYTE *>(header) + sizeof(DROPFILES), names.data(), names.size() * sizeof(wchar_t));
  GlobalUnlock(memory);

  if (!openClipboardWithRetry(window)) {
    GlobalFree(memory);
    return false;
  }
  bool ok = false;
  if (EmptyClipboard()) {
    const UINT ownershipFormat = RegisterClipboardFormatW(L"Deskflow Ownership");
    const UINT dropEffectFormat = RegisterClipboardFormatW(L"Preferred DropEffect");
    const DWORD copyEffect = DROPEFFECT_COPY;
    const BYTE owned = 1;
    putClipboardBytes(ownershipFormat, &owned, sizeof(owned));
    putClipboardBytes(dropEffectFormat, &copyEffect, sizeof(copyEffect));
    if (SetClipboardData(CF_HDROP, memory) != nullptr) {
      memory = nullptr; // the clipboard owns it now
      ok = true;
    }
  }
  CloseClipboard();
  if (memory != nullptr) {
    GlobalFree(memory);
  }
  return ok;
}

//! Read local files from the clipboard only when they are an external CF_HDROP copy.
std::vector<fs::path> readClipboardDropFiles()
{
  std::vector<fs::path> result;
  if (!IsClipboardFormatAvailable(CF_HDROP)) {
    return result;
  }
  if (!openClipboardWithRetry(nullptr)) {
    return result;
  }
  if (HANDLE handle = GetClipboardData(CF_HDROP); handle != nullptr) {
    const auto drop = static_cast<HDROP>(handle);
    const UINT count = DragQueryFileW(drop, 0xFFFFFFFFu, nullptr, 0);
    if (count > 0 && count <= kMaxItems) {
      result.reserve(count);
      for (UINT index = 0; index < count; ++index) {
        const UINT length = DragQueryFileW(drop, index, nullptr, 0);
        if (length == 0 || length >= 32767) {
          result.clear();
          break;
        }
        std::wstring name(length + 1, L'\0');
        if (DragQueryFileW(drop, index, name.data(), length + 1) == 0) {
          result.clear();
          break;
        }
        name.resize(length);
        result.emplace_back(name);
      }
    }
  }
  CloseClipboard();
  return result;
}

std::wstring processUserSid(DWORD processId)
{
  HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
  if (process == nullptr) {
    return {};
  }
  HANDLE token = nullptr;
  if (!OpenProcessToken(process, TOKEN_QUERY, &token)) {
    CloseHandle(process);
    return {};
  }
  DWORD needed = 0;
  GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
  std::wstring result;
  if (needed != 0) {
    std::vector<BYTE> storage(needed);
    if (GetTokenInformation(token, TokenUser, storage.data(), needed, &needed)) {
      const auto *user = reinterpret_cast<const TOKEN_USER *>(storage.data());
      LPWSTR text = nullptr;
      if (ConvertSidToStringSidW(user->User.Sid, &text)) {
        result = text;
        LocalFree(text);
      }
    }
  }
  CloseHandle(token);
  CloseHandle(process);
  return result;
}

bool readPipeExact(HANDLE pipe, char *buffer, size_t size, ULONGLONG deadline, const std::atomic<bool> &stop)
{
  size_t received = 0;
  while (received < size && !stop.load()) {
    DWORD available = 0;
    if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) {
      return false;
    }
    if (available == 0) {
      if (GetTickCount64() >= deadline) {
        return false;
      }
      Sleep(5);
      continue;
    }
    DWORD got = 0;
    const DWORD wanted = static_cast<DWORD>(std::min<size_t>(size - received, available));
    if (!ReadFile(pipe, buffer + received, wanted, &got, nullptr) || got == 0) {
      return false;
    }
    received += got;
  }
  return received == size;
}

void ensureSendToShortcut()
{
  if (qEnvironmentVariableIsSet("DESKFLOW_TEST_NO_SENDTO")) {
    return;
  }
  const QString applicationDir = QCoreApplication::applicationDirPath();
  const QString runner = QDir(applicationDir).filePath(QStringLiteral("deskflow-sendto.exe"));
  if (!QFileInfo::exists(runner)) {
    LOG_WARN("quick send: %s is missing, Send To shortcut not installed", runner.toUtf8().constData());
    return;
  }
  const QString appData = qEnvironmentVariable("APPDATA");
  if (appData.isEmpty()) {
    return;
  }
  const QString sendTo = QDir(appData).filePath(QStringLiteral("Microsoft/Windows/SendTo"));
  if (!QDir().mkpath(sendTo)) {
    return;
  }
  const QString linkFile = QDir(sendTo).filePath(QStringLiteral("Отправить через Deskflow.lnk"));
  IShellLinkW *link = nullptr;
  if (FAILED(CoCreateInstance(
          CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void **>(&link)
      )) ||
      link == nullptr) {
    LOG_WARN("quick send: cannot create Send To shortcut (COM is not initialized)");
    return;
  }
  const auto runnerWide = runner.toStdWString();
  const auto dirWide = applicationDir.toStdWString();
  link->SetPath(runnerWide.c_str());
  link->SetWorkingDirectory(dirWide.c_str());
  link->SetDescription(L"Отправить выбранные файлы на подключённый ПК через Deskflow");
  IPersistFile *persist = nullptr;
  if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&persist))) && persist != nullptr) {
    const auto linkWide = linkFile.toStdWString();
    const HRESULT saved = persist->Save(linkWide.c_str(), TRUE);
    persist->Release();
    if (SUCCEEDED(saved)) {
      LOG_INFO("quick send: Send To shortcut is ready (%s)", linkFile.toUtf8().constData());
    }
  }
  link->Release();
}
#endif

struct ScanResult
{
  bool ok = false;
  ItemList items;
  std::vector<fs::path> sources;
  std::string error;
};

struct Job
{
  uint32_t id = 0;
  JobMode mode = JobMode::Inbox;
  bool outgoing = true;
  std::string peer;
  Phase phase = Phase::Queued;
  uint64_t bytesDone = 0;
  uint64_t bytesTotal = 0;
  uint32_t itemsDone = 0;
  uint32_t itemsTotal = 0;
  CancelReason reason = CancelReason::Unknown;
  std::string detail;
  bool canOpenFolder = false;
  bool canPublish = false;
  bool cancelRequested = false;
  bool holdsClipboard = false;
  fs::path folder;
  std::vector<fs::path> requestedPaths;
  std::vector<fs::path> sources;
  ItemList items;
  std::unique_ptr<FileDragSender> sender;
  std::shared_ptr<FileDragStaging> staging;
  uint32_t announcedItems = 0;
  uint64_t announcedBytes = 0;
  std::chrono::steady_clock::time_point transferStarted{};
  std::chrono::steady_clock::time_point phaseSince{};
  std::chrono::steady_clock::time_point lastActivity{};
};

} // namespace

struct MSWindowsFileTransferManager::Impl
{
  Impl(MSWindowsFileTransferManager *owner_, bool primary_, SendMessage send_, void *window_)
      : owner(owner_),
        primary(primary_),
        send(std::move(send_)),
        window(static_cast<HWND>(window_))
  {
    std::random_device device;
    rng.seed((static_cast<uint64_t>(device()) << 32) ^ device());
    inbox = defaultInboxDir();
    stagingRoot = FileDragStaging::defaultRoot();
  }

  ~Impl()
  {
    abortScan = true;
    if (scanThread.joinable()) {
      scanThread.join();
    }
  }

  static fs::path defaultInboxDir()
  {
    const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (!downloads.isEmpty()) {
      return fs::path(QDir::toNativeSeparators(downloads).toStdWString()) / L"Deskflow";
    }
    return fs::path(QDir::toNativeSeparators(QDir::homePath()).toStdWString()) / L"Downloads" / L"Deskflow";
  }

  QString encode(const QJsonObject &object) const
  {
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
  }

  Job *findJob(uint32_t id)
  {
    for (const auto &job : jobs) {
      if (job->id == id) {
        return job.get();
      }
    }
    return nullptr;
  }

  const Job *findJob(uint32_t id) const
  {
    for (const auto &job : jobs) {
      if (job->id == id) {
        return job.get();
      }
    }
    return nullptr;
  }

  uint32_t nextJobId()
  {
    std::uniform_int_distribution<uint32_t> distribution(1, 0x7fffffffU);
    uint32_t id = distribution(rng) | 0x80000000U;
    while (id == 0 || findJob(id) != nullptr) {
      id = distribution(rng) | 0x80000000U;
    }
    return id;
  }

  //! Only use a job peer when the choice is unambiguous. Active mouse position is not
  //! trusted as a routing key: picking the only eligible peer can never send to a wrong PC.
  const FileTransferPeerInfo *pickJobPeer(JobMode mode) const
  {
    if ((localCaps & kCapJobs) == 0) {
      return nullptr;
    }
    const FileTransferPeerInfo *found = nullptr;
    int count = 0;
    for (const auto &peer : peers) {
      const bool available = mode == JobMode::Clipboard ? fileClipboardAvailable(localCaps, peer.remoteCaps)
                                                        : jobTransferAvailable(localCaps, peer.remoteCaps);
      if (available) {
        found = &peer;
        ++count;
      }
    }
    return count == 1 ? found : nullptr;
  }

  bool hasPeer(const std::string &name) const
  {
    return std::any_of(peers.begin(), peers.end(), [&](const auto &peer) { return peer.name == name; });
  }

  // status snapshot

  void publishStatus()
  {
    QJsonArray peerArray;
    for (const auto &peer : peers) {
      QJsonObject row;
      row.insert(QStringLiteral("name"), QString::fromStdString(peer.name));
      row.insert(QStringLiteral("protocolMinor"), peer.protocolMinor);
      row.insert(QStringLiteral("caps"), static_cast<qint64>(peer.remoteCaps));
      row.insert(QStringLiteral("canSendToPeer"), peer.canSendToPeer);
      row.insert(QStringLiteral("canReceiveFromPeer"), peer.canReceiveFromPeer);
      row.insert(QStringLiteral("canSendFiles"), jobTransferAvailable(localCaps, peer.remoteCaps));
      row.insert(QStringLiteral("canReceiveFiles"), jobTransferAvailable(localCaps, peer.remoteCaps));
      row.insert(QStringLiteral("canClipboardFiles"), fileClipboardAvailable(localCaps, peer.remoteCaps));
      peerArray.append(row);
    }

    QJsonObject root;
    root.insert(QStringLiteral("v"), 1);
    root.insert(QStringLiteral("seq"), static_cast<qint64>(++statusSequence));
    root.insert(QStringLiteral("role"), primary ? QStringLiteral("server") : QStringLiteral("client"));
    root.insert(QStringLiteral("localCaps"), static_cast<qint64>(localCaps));
    root.insert(QStringLiteral("hasJobEngine"), handlesJobs());
    root.insert(QStringLiteral("peers"), peerArray);
    root.insert(QStringLiteral("generatedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    statusSnapshot = root;

    const auto encoded = encode(root);
    if (encoded == lastStatus) {
      return;
    }
    lastStatus = encoded;
    ipcSendTransientToClient(QStringLiteral("filedrag-status"), encoded);
  }

  bool handlesJobs() const
  {
    return (localCaps & kCapJobs) != 0;
  }

  // jobs snapshot

  QJsonObject jobJson(const Job &job) const
  {
    QJsonObject row;
    row.insert(QStringLiteral("id"), static_cast<qint64>(job.id));
    row.insert(
        QStringLiteral("mode"), job.mode == JobMode::Inbox ? QStringLiteral("inbox") : QStringLiteral("clipboard")
    );
    row.insert(QStringLiteral("direction"), job.outgoing ? QStringLiteral("outgoing") : QStringLiteral("incoming"));
    row.insert(QStringLiteral("peer"), QString::fromStdString(job.peer));
    row.insert(QStringLiteral("state"), QString::fromLatin1(phaseName(job.phase)));
    row.insert(QStringLiteral("detail"), QString::fromStdString(job.detail));
    row.insert(QStringLiteral("bytesDone"), static_cast<qint64>(job.bytesDone));
    row.insert(QStringLiteral("bytesTotal"), static_cast<qint64>(job.bytesTotal));
    row.insert(QStringLiteral("itemsDone"), static_cast<qint64>(job.itemsDone));
    row.insert(QStringLiteral("itemsTotal"), static_cast<qint64>(job.itemsTotal));
    row.insert(QStringLiteral("canCancel"), isCancelable(job.phase));
    row.insert(QStringLiteral("canOpenFolder"), job.canOpenFolder);
    row.insert(QStringLiteral("canPublish"), job.canPublish);

    double speed = 0.0;
    qint64 eta = 0;
    if (job.phase == Phase::Transferring && job.transferStarted.time_since_epoch().count() != 0) {
      const double elapsed =
          std::chrono::duration<double>(std::chrono::steady_clock::now() - job.transferStarted).count();
      if (elapsed > 0.05) {
        speed = static_cast<double>(job.bytesDone) / elapsed;
        if (speed > 0.5 && job.bytesTotal > job.bytesDone) {
          eta = static_cast<qint64>((job.bytesTotal - job.bytesDone) / speed);
        }
      }
    }
    row.insert(QStringLiteral("speedBps"), speed);
    row.insert(QStringLiteral("etaSeconds"), eta);
    return row;
  }

  void pruneJobs()
  {
    int terminal = 0;
    for (const auto &job : jobs) {
      if (isTerminal(job->phase)) {
        ++terminal;
      }
    }
    // Keep active jobs plus 20 finished jobs. Clipboard jobs still referenced by the
    // local CF_HDROP are never removed here: deleting their files would break a paste.
    for (auto it = jobs.begin(); it != jobs.end() && terminal > 20;) {
      if (isTerminal((*it)->phase) && !(*it)->holdsClipboard) {
        it = jobs.erase(it);
        --terminal;
      } else {
        ++it;
      }
    }
  }

  void publishJobs(bool force)
  {
    const auto now = std::chrono::steady_clock::now();
    if (!force && lastJobsPublish.time_since_epoch().count() != 0 &&
        now - lastJobsPublish < std::chrono::milliseconds(160)) {
      return;
    }
    lastJobsPublish = now;

    QJsonArray array;
    for (const auto &job : jobs) {
      if (!isTerminal(job->phase)) {
        array.append(jobJson(*job));
      }
    }
    for (auto it = jobs.rbegin(); it != jobs.rend(); ++it) {
      if (isTerminal((*it)->phase)) {
        array.append(jobJson(**it));
      }
    }

    QJsonObject root;
    root.insert(QStringLiteral("v"), 1);
    root.insert(QStringLiteral("seq"), static_cast<qint64>(++jobsSequence));
    root.insert(QStringLiteral("jobs"), array);
    jobsSnapshot = root;
    const auto encoded = encode(root);
    if (encoded == lastJobs) {
      return;
    }
    lastJobs = encoded;
    ipcSendTransientToClient(QStringLiteral("filedrag-jobs"), encoded);
  }

  void sendMessage(const Message &message)
  {
    if (send) {
      send(message);
    }
  }

  void updateBytes(Job &job)
  {
    if (job.sender != nullptr) {
      job.bytesDone = std::min(job.bytesTotal, job.sender->bytesSent());
    }
  }

  // terminal transitions

  void finishOutgoing(Job &job, Phase phase, const QString &detail = {})
  {
    if (job.sender != nullptr) {
      job.sender->stop();
      job.sender.reset();
    }
    if (activeOutgoingId == job.id) {
      activeOutgoingId = 0;
    }
    job.phase = phase;
    job.detail = detail.toStdString();
    job.canOpenFolder = phase == Phase::Completed && !job.folder.empty();
    job.canPublish = false;
    pruneJobs();
    publishJobs(true);
    startNextOutgoing();
  }

  void finishIncoming(Job &job, Phase phase, const QString &detail = {})
  {
    if (job.staging != nullptr) {
      job.staging->cancel();
      job.staging.reset();
    }
    if (incomingJobId == job.id) {
      incomingJobId = 0;
    }
    job.phase = phase;
    job.detail = detail.toStdString();
    job.canOpenFolder = phase == Phase::Completed && !job.folder.empty();
    job.canPublish = false;
    pruneJobs();
    publishJobs(true);
  }

  void failIncomingAndNotify(Job &job, CancelReason reason, const QString &detail)
  {
    job.reason = reason;
    const bool wasAccepted = job.phase == Phase::Accepted;
    if (wasAccepted) {
      sendMessage(Message::jobAccept(job.id, false, reason));
    } else {
      sendMessage(Message::jobState(job.id, JobState::Failed, job.itemsDone, job.bytesDone));
    }
    finishIncoming(job, Phase::Failed, detail);
  }

  bool ensureDirectory(const fs::path &path, std::string *error = nullptr) const
  {
    std::error_code ec;
    fs::create_directories(path, ec);
    if (ec) {
      if (error != nullptr) {
        *error = ec.message();
      }
      return false;
    }
    return fs::is_directory(path, ec);
  }

  bool startOutgoing(const std::vector<fs::path> &paths, JobMode mode, bool reportFailure = false)
  {
    if (paths.empty() || !handlesJobs()) {
      return false;
    }
    const FileTransferPeerInfo *peer = pickJobPeer(mode);
    if (peer == nullptr) {
      if (reportFailure) {
        auto job = std::make_unique<Job>();
        job->id = nextJobId();
        job->mode = mode;
        job->outgoing = true;
        job->phase = Phase::Failed;
        job->detail = mode == JobMode::Clipboard ? "Нет одного подключённого ПК с поддержкой файлового буфера"
                                                 : "Нет одного подключённого ПК с поддержкой быстрой отправки";
        job->phaseSince = job->lastActivity = std::chrono::steady_clock::now();
        jobs.push_back(std::move(job));
        pruneJobs();
        publishJobs(true);
      }
      return false;
    }
    auto job = std::make_unique<Job>();
    job->id = nextJobId();
    job->mode = mode;
    job->outgoing = true;
    job->peer = peer->name;
    job->phase = Phase::Queued;
    job->requestedPaths = paths;
    job->phaseSince = job->lastActivity = std::chrono::steady_clock::now();
    const uint32_t id = job->id;
    jobs.push_back(std::move(job));
    outgoingQueue.push_back(id);
    publishJobs(true);
    startNextOutgoing();
    return true;
  }

  // outgoing pipeline

  void startNextOutgoing()
  {
    if (activeOutgoingId != 0 || scanThread.joinable()) {
      return;
    }
    while (!outgoingQueue.empty()) {
      const uint32_t id = outgoingQueue.front();
      outgoingQueue.pop_front();
      Job *job = findJob(id);
      if (job == nullptr || job->phase != Phase::Queued) {
        continue;
      }
      job->phase = Phase::Preparing;
      activeOutgoingId = id;
      publishJobs(true);

      const auto roots = job->requestedPaths;
      abortScan = false;
      scanThread = std::thread([this, id, roots] {
        auto result = std::make_shared<ScanResult>();
        result->ok = scanItems(roots, result->items, result->sources, &result->error);
        if (abortScan.load()) {
          return;
        }
        auto *context = owner;
        QMetaObject::invokeMethod(
            context, [context, id, result] { context->m_impl->onScanFinished(id, result); }, Qt::QueuedConnection
        );
      });
      return;
    }
  }

  void onScanFinished(uint32_t id, const std::shared_ptr<ScanResult> &result)
  {
    if (scanThread.joinable()) {
      scanThread.join();
    }
    Job *job = findJob(id);
    if (job == nullptr || job->phase != Phase::Preparing || activeOutgoingId != id) {
      return;
    }
    if (job->cancelRequested) {
      finishOutgoing(*job, Phase::Cancelled, reasonText(CancelReason::User));
      return;
    }
    if (!result->ok) {
      finishOutgoing(
          *job, Phase::Failed,
          QStringLiteral("Не удалось подготовить файлы: %1").arg(QString::fromStdString(result->error))
      );
      return;
    }
    job->items = std::move(result->items);
    job->sources = std::move(result->sources);
    job->bytesTotal = 0;
    for (const auto &item : job->items) {
      if (!item.isDirectory) {
        job->bytesTotal += item.size;
      }
    }
    job->itemsTotal = static_cast<uint32_t>(job->items.size());
    if (job->items.empty()) {
      finishOutgoing(*job, Phase::Failed, QStringLiteral("Нет файлов для отправки"));
      return;
    }
    job->phase = Phase::WaitingAccept;
    job->phaseSince = job->lastActivity = std::chrono::steady_clock::now();
    job->detail.clear();
    publishJobs(true);
    sendMessage(Message::jobOpen(id, job->mode, job->itemsTotal, job->bytesTotal));
  }

  // incoming pipeline

  void acceptJobOpen(const Message &message)
  {
    if (!handlesJobs() || resumesJob(message.dragId)) {
      sendMessage(Message::jobAccept(message.dragId, false, CancelReason::Busy));
      return;
    }
    if (peers.size() != 1) {
      // The incoming JobOpen itself has no sender name. Until jobs carry a peer identity,
      // only accept while there is exactly one connected peer; this keeps Transfer Center
      // attribution and disconnect handling honest.
      sendMessage(Message::jobAccept(message.dragId, false, CancelReason::Busy));
      return;
    }
    const auto mode = static_cast<JobMode>(message.flags);
    if (mode != JobMode::Inbox && mode != JobMode::Clipboard) {
      sendMessage(Message::jobAccept(message.dragId, false, CancelReason::Unsupported));
      return;
    }
    if (incomingJobId != 0) {
      sendMessage(Message::jobAccept(message.dragId, false, CancelReason::Busy));
      return;
    }
    if (mode == JobMode::Clipboard && (localCaps & kCapClipboardFiles) == 0) {
      sendMessage(Message::jobAccept(message.dragId, false, CancelReason::Unsupported));
      return;
    }
    if (mode == JobMode::Inbox && !ensureDirectory(inbox)) {
      sendMessage(Message::jobAccept(message.dragId, false, CancelReason::WriteFailed));
      return;
    }

    auto job = std::make_unique<Job>();
    job->id = message.dragId;
    job->mode = mode;
    job->outgoing = false;
    job->peer = peers.size() == 1 ? peers.front().name : std::string();
    job->phase = Phase::Accepted;
    job->phaseSince = job->lastActivity = std::chrono::steady_clock::now();
    job->announcedItems = message.index;
    job->announcedBytes = message.size;
    job->itemsTotal = message.index;
    job->bytesTotal = message.size;
    incomingJobId = job->id;
    jobs.push_back(std::move(job));
    sendMessage(Message::jobAccept(message.dragId, true));
    publishJobs(true);
  }

  bool resumesJob(uint32_t id) const
  {
    return findJob(id) != nullptr;
  }

  void beginIncoming(Job &job, const Message &message)
  {
    if (job.staging != nullptr) {
      failIncomingAndNotify(job, CancelReason::Invalid, QStringLiteral("Повторное начало передачи"));
      return;
    }
    job.staging = std::make_shared<FileDragStaging>(stagingRoot);
    CancelReason reason = CancelReason::Invalid;
    std::string error;
    if (!job.staging->begin(job.id, message.items, reason, &error)) {
      failIncomingAndNotify(job, reason, reasonText(reason));
      return;
    }
    if (message.items.size() != job.announcedItems || job.staging->totalBytes() != job.announcedBytes) {
      failIncomingAndNotify(
          job, CancelReason::Invalid, QStringLiteral("Список файлов изменился после начала передачи")
      );
      return;
    }
    job.phase = Phase::Transferring;
    job.transferStarted = std::chrono::steady_clock::now();
    job.phaseSince = job.lastActivity = job.transferStarted;
    job.bytesDone = 0;
    job.itemsDone = 0;
    job.bytesTotal = job.staging->totalBytes();
    job.itemsTotal = static_cast<uint32_t>(job.staging->entries().size());
    job.detail.clear();
    publishJobs(true);
  }

  void commitIncomingInbox(Job &job)
  {
    std::vector<fs::path> placed;
    std::string error;
    if (!ensureDirectory(inbox, &error) || !job.staging->moveInto(inbox, &placed, &error)) {
      failIncomingAndNotify(job, CancelReason::WriteFailed, reasonText(CancelReason::WriteFailed));
      return;
    }
    const auto bytes = job.staging->totalBytes();
    job.staging.reset(); // the staging folder is empty now; placed files are in the inbox
    job.folder = inbox;
    job.phase = Phase::Completed;
    job.bytesDone = bytes;
    job.bytesTotal = bytes;
    job.itemsDone = job.itemsTotal;
    job.detail.clear();
    job.canOpenFolder = true;
    job.canPublish = false;
    job.reason = CancelReason::Unknown;
    if (incomingJobId == job.id) {
      incomingJobId = 0;
    }
    sendMessage(Message::jobState(job.id, JobState::Completed, job.itemsDone, job.bytesDone));
    pruneJobs();
    publishJobs(true);
  }

  void markIncomingReady(Job &job)
  {
    job.phase = Phase::Ready;
    job.phaseSince = job.lastActivity = std::chrono::steady_clock::now();
    job.folder = job.staging != nullptr ? job.staging->stagingDir() : fs::path();
    job.canOpenFolder = !job.folder.empty();
    job.canPublish = true;
    job.bytesDone = job.bytesTotal;
    job.itemsDone = job.itemsTotal;
    job.detail.clear();
    publishJobs(true);
    sendMessage(Message::jobState(job.id, JobState::Ready, job.itemsDone, job.bytesDone));
  }

  void publishIncomingClipboard(Job &job)
  {
    if (job.staging == nullptr || job.phase != Phase::Ready) {
      return;
    }
    const fs::path target = inbox.parent_path() / L"Deskflow Clipboard" / (L"job-" + std::to_wstring(job.id));
    if (!ensureDirectory(target)) {
      failIncomingAndNotify(job, CancelReason::WriteFailed, reasonText(CancelReason::WriteFailed));
      return;
    }
    std::vector<fs::path> placed;
    std::string error;
    if (!job.staging->moveInto(target, &placed, &error)) {
      std::error_code ignored;
      fs::remove_all(target, ignored);
      failIncomingAndNotify(job, CancelReason::WriteFailed, reasonText(CancelReason::WriteFailed));
      return;
    }
    bool published = false;
#ifdef Q_OS_WIN
    published = publishClipboardDrop(window, placed);
#endif
    if (!published) {
      std::error_code ignored;
      fs::remove_all(target, ignored);
      failIncomingAndNotify(job, CancelReason::DropFailed, QStringLiteral("Не удалось поместить файлы в буфер обмена"));
      return;
    }
    const auto bytes = job.staging->totalBytes();
    job.staging.reset(); // the data lives in the clipboard folder now
    job.folder = target;
    job.phase = Phase::Completed;
    job.bytesDone = bytes;
    job.bytesTotal = bytes;
    job.itemsDone = job.itemsTotal;
    job.detail.clear();
    job.canOpenFolder = true;
    job.canPublish = false;
    job.holdsClipboard = true;
    job.reason = CancelReason::Unknown;
    if (incomingJobId == job.id) {
      incomingJobId = 0;
    }
    sendMessage(Message::jobState(job.id, JobState::Completed, job.itemsDone, job.bytesDone));
    pruneJobs();
    publishJobs(true);
  }

  void updateIncomingData(Job &job, const Message &message)
  {
    using enum Message::Type;
    if (message.type == Cancel) {
      if (job.staging != nullptr) {
        job.staging->cancel();
        job.staging.reset();
      }
      if (incomingJobId == job.id) {
        incomingJobId = 0;
      }
      job.phase = message.reason == CancelReason::User ? Phase::Cancelled : Phase::Interrupted;
      job.detail = reasonText(message.reason).toStdString();
      pruneJobs();
      publishJobs(true);
      return;
    }
    if (message.type == Begin) {
      beginIncoming(job, message);
      return;
    }
    if (job.staging == nullptr || (job.phase != Phase::Transferring && job.phase != Phase::Committing)) {
      return;
    }
    switch (message.type) {
    case FileStart:
      if ((message.index >= job.staging->entries().size()) || !job.staging->fileStart(message.index, message.size)) {
        failIncomingAndNotify(job, CancelReason::WriteFailed, reasonText(CancelReason::WriteFailed));
        return;
      }
      job.lastActivity = std::chrono::steady_clock::now();
      break;
    case Chunk:
      if (!job.staging->write(message.index, message.data)) {
        failIncomingAndNotify(job, CancelReason::WriteFailed, reasonText(CancelReason::WriteFailed));
        return;
      }
      sendMessage(Message::ack(job.id, message.seq));
      job.lastActivity = std::chrono::steady_clock::now();
      job.bytesDone = job.staging->receivedBytes();
      publishJobs(false);
      break;
    case FileEnd:
      if (!job.staging->fileEnd(message.index)) {
        failIncomingAndNotify(job, CancelReason::WriteFailed, reasonText(CancelReason::WriteFailed));
        return;
      }
      job.lastActivity = std::chrono::steady_clock::now();
      ++job.itemsDone;
      job.bytesDone = job.staging->receivedBytes();
      if (job.staging->isComplete()) {
        if (job.mode == JobMode::Inbox) {
          commitIncomingInbox(job);
        } else {
          markIncomingReady(job);
        }
        return;
      }
      publishJobs(false);
      break;
    default:
      break;
    }
  }

  // peer messages

  void handleJobOpen(const Message &message)
  {
    acceptJobOpen(message);
  }

  void handleJobAccept(const Message &message)
  {
    Job *job = findJob(message.dragId);
    if (job == nullptr || !job->outgoing || job->phase != Phase::WaitingAccept) {
      return;
    }
    if (message.flags == 0) {
      finishOutgoing(*job, Phase::Failed, reasonText(message.reason));
      return;
    }
    if (job->items.empty() || job->sources.size() != job->items.size()) {
      sendMessage(Message::jobCancel(job->id, CancelReason::Invalid));
      finishOutgoing(*job, Phase::Failed, reasonText(CancelReason::Invalid));
      return;
    }
    job->phase = Phase::Transferring;
    job->transferStarted = std::chrono::steady_clock::now();
    job->phaseSince = job->lastActivity = job->transferStarted;
    job->bytesDone = 0;
    job->itemsDone = 0;
    job->detail.clear();
    job->sender = std::make_unique<FileDragSender>(job->id, job->items, job->sources, [this](Message &&outgoing) {
      sendMessage(outgoing);
    });
    publishJobs(true);

    Message begin;
    begin.type = Message::Type::Begin;
    begin.dragId = job->id;
    begin.flags = 0;
    begin.items = job->items;
    sendMessage(begin);
    job->sender->pump();
    updateBytes(*job);
    if (job->sender->hasFailed()) {
      const CancelReason reason = job->sender->failReason();
      sendMessage(Message::jobCancel(job->id, reason));
      finishOutgoing(*job, Phase::Failed, reasonText(reason));
      return;
    }
    if (job->sender->isFinished() || job->sender->isAllSent()) {
      job->phase = Phase::Committing;
      job->phaseSince = job->lastActivity = std::chrono::steady_clock::now();
      job->itemsDone = job->itemsTotal;
    }
    publishJobs(true);
  }

  void handleJobState(const Message &message)
  {
    Job *job = findJob(message.dragId);
    if (job == nullptr || !job->outgoing) {
      return;
    }
    const auto state = static_cast<JobState>(message.flags);
    switch (state) {
    case JobState::Completed:
      job->bytesDone = std::max(job->bytesDone, message.size);
      job->itemsDone = job->itemsTotal;
      job->folder = job->sources.empty() ? fs::path() : job->sources.front().parent_path();
      finishOutgoing(*job, Phase::Completed);
      return;
    case JobState::Failed:
      finishOutgoing(*job, Phase::Failed, QStringLiteral("Второй ПК не смог сохранить файлы"));
      return;
    case JobState::Cancelled:
      finishOutgoing(*job, Phase::Cancelled, reasonText(message.reason));
      return;
    case JobState::Ready:
      if (job->mode == JobMode::Clipboard) {
        job->phase = Phase::Committing;
        job->phaseSince = job->lastActivity = std::chrono::steady_clock::now();
        job->detail = "Подготавливаем файлы в буфере обмена на втором ПК";
        sendMessage(Message::jobPublish(job->id, true));
        publishJobs(true);
      }
      return;
    case JobState::Accepted:
    case JobState::Transferring:
      job->bytesDone = std::max(job->bytesDone, message.size);
      publishJobs(false);
      return;
    }
  }

  void handleJobCancel(const Message &message)
  {
    Job *job = findJob(message.dragId);
    if (job == nullptr || isTerminal(job->phase)) {
      return;
    }
    const QString detail = reasonText(message.reason);
    if (job->outgoing) {
      finishOutgoing(
          *job, message.reason == CancelReason::ConnectionLost ? Phase::Interrupted : Phase::Cancelled, detail
      );
    } else {
      finishIncoming(
          *job, message.reason == CancelReason::ConnectionLost ? Phase::Interrupted : Phase::Cancelled, detail
      );
    }
  }

  void handleJobPublish(const Message &message)
  {
    Job *job = findJob(message.dragId);
    if (job == nullptr || job->outgoing || job->mode != JobMode::Clipboard || job->phase != Phase::Ready) {
      return;
    }
    if (message.flags == 1) {
      publishIncomingClipboard(*job);
    } else {
      failIncomingAndNotify(*job, CancelReason::User, QStringLiteral("Второй ПК не разрешил публикацию в буфер"));
    }
  }

  void handleOutgoingData(Job &job, const Message &message)
  {
    using enum Message::Type;
    if (message.type == Ack && job.sender != nullptr) {
      job.sender->onAck(message.seq);
      job.lastActivity = std::chrono::steady_clock::now();
      updateBytes(job);
      if (job.sender->hasFailed()) {
        const CancelReason reason = job.sender->failReason();
        sendMessage(Message::jobCancel(job.id, reason));
        finishOutgoing(job, Phase::Failed, reasonText(reason));
        return;
      }
      if (job.sender->isFinished()) {
        job.phase = Phase::Committing;
        job.phaseSince = job.lastActivity = std::chrono::steady_clock::now();
        job.itemsDone = job.itemsTotal;
      }
      publishJobs(false);
      return;
    }
    if (message.type == Cancel) {
      finishOutgoing(
          job, message.reason == CancelReason::ConnectionLost ? Phase::Interrupted : Phase::Cancelled,
          reasonText(message.reason)
      );
    }
  }

  void cancelJobLocally(Job &job)
  {
    if (isTerminal(job.phase)) {
      return;
    }
    if (job.phase == Phase::Preparing) {
      job.cancelRequested = true;
      job.detail = "Отмена…";
      publishJobs(true);
      return;
    }
    if (job.phase == Phase::Ready) {
      if (job.outgoing) {
        sendMessage(Message::jobPublish(job.id, false));
      }
      finishIncoming(job, Phase::Cancelled, reasonText(CancelReason::User));
      return;
    }
    if (job.outgoing) {
      if (job.phase != Phase::Queued) {
        sendMessage(Message::jobCancel(job.id, CancelReason::User));
      }
      finishOutgoing(job, Phase::Cancelled, reasonText(CancelReason::User));
    } else {
      sendMessage(Message::jobCancel(job.id, CancelReason::User));
      finishIncoming(job, Phase::Cancelled, reasonText(CancelReason::User));
    }
  }

  void connectionLost(Job &job)
  {
    if (job.outgoing) {
      finishOutgoing(job, Phase::Interrupted, reasonText(CancelReason::ConnectionLost));
    } else {
      finishIncoming(job, Phase::Interrupted, reasonText(CancelReason::ConnectionLost));
    }
  }

  // UI operations

  void openFolder(const Job &job)
  {
    if (job.folder.empty()) {
      return;
    }
    std::error_code ec;
    if (!fs::is_directory(job.folder, ec)) {
      return;
    }
    QProcess::startDetached(QStringLiteral("explorer.exe"), {QDir::toNativeSeparators(utf8Path(job.folder))});
  }

  void runWatchdog()
  {
    const auto now = std::chrono::steady_clock::now();
    std::vector<uint32_t> timedOut;
    for (const auto &job : jobs) {
      if (isTerminal(job->phase) || job->phase == Phase::Queued || job->phase == Phase::Preparing) {
        continue;
      }
      std::chrono::seconds limit{0};
      auto since = job->lastActivity;
      if (job->phase == Phase::WaitingAccept) {
        limit = std::chrono::seconds(20);
        since = job->phaseSince;
      } else if (job->phase == Phase::Transferring) {
        limit = std::chrono::seconds(30);
        since = job->lastActivity;
      } else if (job->phase == Phase::Committing) {
        limit = std::chrono::seconds(60);
        since = job->phaseSince;
      } else if (job->phase == Phase::Accepted) {
        limit = std::chrono::seconds(15);
        since = job->phaseSince;
      } else if (job->phase == Phase::Ready) {
        limit = std::chrono::seconds(60);
        since = job->phaseSince;
      }
      if (limit.count() > 0 && now - since >= limit) {
        timedOut.push_back(job->id);
      }
    }
    for (uint32_t id : timedOut) {
      Job *job = findJob(id);
      if (job == nullptr || isTerminal(job->phase)) {
        continue;
      }
      LOG_WARN("file transfer %u timed out in state %s", id, phaseName(job->phase));
      sendMessage(Message::jobCancel(id, CancelReason::Timeout));
      if (job->outgoing) {
        finishOutgoing(*job, Phase::Failed, reasonText(CancelReason::Timeout));
      } else {
        finishIncoming(*job, Phase::Failed, reasonText(CancelReason::Timeout));
      }
    }
  }

  void scheduleWatchdog()
  {
    QTimer::singleShot(1000, owner, [this] {
      runWatchdog();
      scheduleWatchdog();
    });
  }

#ifdef Q_OS_WIN
  //! Drop published clipboard folders once the Windows clipboard no longer references them.
  void releaseUnusedClipboardHolds()
  {
    const auto current = readClipboardDropFiles();
    bool released = false;
    for (const auto &job : jobs) {
      if (!job->holdsClipboard) {
        continue;
      }
      const bool stillOnClipboard = std::any_of(current.begin(), current.end(), [&](const fs::path &path) {
        return path.parent_path() == job->folder;
      });
      if (!stillOnClipboard) {
        std::error_code ec;
        fs::remove_all(job->folder, ec);
        job->holdsClipboard = false;
        job->canOpenFolder = false;
        job->detail = "Файлы из буфера обмена заменены";
        released = true;
      }
    }
    if (released) {
      pruneJobs();
      publishJobs(true);
    }
  }

  void startSendToPipe()
  {
    if (qEnvironmentVariableIsSet("DESKFLOW_TEST_NO_SENDTO_PIPE")) {
      return;
    }
    userSid = deskflow::filedrag::sendtopipe::currentUserSid();
    pipeName = deskflow::filedrag::sendtopipe::pipeNameForUser();
    if (userSid.empty() || pipeName.empty()) {
      LOG_WARN("quick send: cannot determine the current user or session");
      return;
    }
    const std::wstring sddl = L"D:P(A;;GA;;;SY)(A;;GA;;;" + userSid + L")";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr)) {
      LOG_WARN("quick send: cannot build the named pipe security descriptor");
      return;
    }
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor;
    attributes.bInheritHandle = FALSE;
    const HANDLE created = CreateNamedPipeW(
        pipeName.c_str(), PIPE_ACCESS_INBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, 65536, 0, &attributes
    );
    LocalFree(descriptor);
    if (created == INVALID_HANDLE_VALUE) {
      LOG_WARN("quick send: cannot create the per-user pipe (another Deskflow may be running)");
      return;
    }
    pipeHandle.store(created);
    pipeThread = std::thread([this] { pipeLoop(); });
  }

  void stopSendToPipe()
  {
    stopPipe.store(true);
    if (pipeHandle.load() != INVALID_HANDLE_VALUE) {
      if (pipeThread.joinable()) {
        // Wake a thread blocked in ConnectNamedPipe and cancel any synchronous I/O.
        CancelSynchronousIo(pipeThread.native_handle());
      }
      HANDLE wake = CreateFileW(pipeName.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
      if (wake != INVALID_HANDLE_VALUE) {
        CloseHandle(wake);
      }
    }
    if (pipeThread.joinable()) {
      pipeThread.join();
    }
    if (HANDLE handle = pipeHandle.exchange(INVALID_HANDLE_VALUE); handle != INVALID_HANDLE_VALUE) {
      DisconnectNamedPipe(handle);
      CloseHandle(handle);
    }
  }

  void pipeLoop()
  {
    while (!stopPipe.load()) {
      const HANDLE handle = pipeHandle.load();
      if (handle == INVALID_HANDLE_VALUE) {
        break;
      }
      const BOOL connected = ConnectNamedPipe(handle, nullptr);
      if (!connected) {
        const DWORD error = GetLastError();
        if (stopPipe.load()) {
          break;
        }
        // A client can connect and close between our calls; Windows then reports
        // ERROR_NO_DATA. The request may still be in the pipe, so try to read it.
        if (error != ERROR_PIPE_CONNECTED && error != ERROR_NO_DATA) {
          LOG_WARN("quick send: ConnectNamedPipe failed: %lu", error);
          DisconnectNamedPipe(handle);
          Sleep(50);
          continue;
        }
      }
      if (!stopPipe.load()) {
        servePipeClient(handle);
      }
      DisconnectNamedPipe(handle);
    }
  }

  void servePipeClient(HANDLE handle)
  {
    ULONG clientPid = 0;
    if (!GetNamedPipeClientProcessId(handle, &clientPid) || processUserSid(clientPid) != userSid) {
      LOG_WARN("quick send: refused a pipe client from another user or unknown process");
      return;
    }
    char header[8];
    if (!readPipeExact(handle, header, sizeof(header), GetTickCount64() + 2000, stopPipe)) {
      return;
    }
    uint32_t payload = 0;
    memcpy(&payload, header + 4, sizeof(payload));
    if (memcmp(header, "DFS1", 4) != 0 || payload == 0 ||
        payload > deskflow::filedrag::sendtopipe::kMaxRequestBytes - 8) {
      return;
    }
    std::vector<char> request(8 + payload);
    memcpy(request.data(), header, sizeof(header));
    if (!readPipeExact(handle, request.data() + 8, payload, GetTickCount64() + 5000, stopPipe)) {
      return;
    }
    std::vector<std::wstring> widePaths;
    if (!deskflow::filedrag::sendtopipe::decodeRequest(request.data(), request.size(), widePaths)) {
      LOG_WARN("quick send: malformed pipe request");
      return;
    }
    std::vector<fs::path> paths;
    paths.reserve(widePaths.size());
    for (const auto &wide : widePaths) {
      fs::path path(wide);
      if (!path.is_absolute()) {
        LOG_WARN("quick send: refused a relative path");
        return;
      }
      paths.push_back(std::move(path));
    }
    auto *context = owner;
    QMetaObject::invokeMethod(
        context,
        [context, paths = std::move(paths)] {
          if (!context->startInboxSend(paths)) {
            LOG_WARN("quick send: no single eligible peer to receive the files (start Deskflow and connect one PC)");
          }
        },
        Qt::QueuedConnection
    );
  }
#endif

  MSWindowsFileTransferManager *owner = nullptr;
  bool primary = true;
  SendMessage send;
  HWND window = nullptr;
  uint32_t localCaps = 0;
  std::vector<FileTransferPeerInfo> peers;
  std::vector<std::unique_ptr<Job>> jobs;
  std::deque<uint32_t> outgoingQueue;
  uint32_t activeOutgoingId = 0;
  uint32_t incomingJobId = 0;
  std::mt19937_64 rng;
  QString lastStatus;
  QString lastJobs;
  QJsonObject statusSnapshot;
  QJsonObject jobsSnapshot;
  uint64_t statusSequence = 0;
  uint64_t jobsSequence = 0;
  std::chrono::steady_clock::time_point lastJobsPublish{};
  std::thread scanThread;
  std::atomic<bool> abortScan{false};
  fs::path inbox;
  fs::path stagingRoot;
  std::vector<fs::path> lastClipboardPaths;
  std::wstring userSid;
  std::wstring pipeName;
  std::atomic<HANDLE> pipeHandle{INVALID_HANDLE_VALUE};
  std::thread pipeThread;
  std::atomic<bool> stopPipe{false};
};

// ---------------------------------------------------------------------------
// public API

MSWindowsFileTransferManager::MSWindowsFileTransferManager(
    bool primary, SendMessage sendMessage, void *windowHandle, QObject *parent
)
    : QObject(parent),
      m_impl(std::make_unique<Impl>(this, primary, std::move(sendMessage), windowHandle))
{
  m_impl->publishStatus();
#ifdef Q_OS_WIN
  ensureSendToShortcut();
  m_impl->startSendToPipe();
#endif
  m_impl->scheduleWatchdog();
}

MSWindowsFileTransferManager::~MSWindowsFileTransferManager()
{
#ifdef Q_OS_WIN
  m_impl->stopSendToPipe();
#endif
}

void MSWindowsFileTransferManager::setLocalCapabilities(uint32_t caps)
{
  if (m_impl->localCaps == caps) {
    return;
  }
  m_impl->localCaps = caps;
  m_impl->publishStatus();
}

void MSWindowsFileTransferManager::setPeers(std::vector<FileTransferPeerInfo> peers)
{
  if (m_impl->peers == peers) {
    return;
  }
  m_impl->peers = std::move(peers);
  m_impl->publishStatus();

  // A lost peer must not leave a job waiting forever. Copy the ids first: finishing a
  // job can start the next queued one and mutate the job list.
  std::vector<uint32_t> lost;
  for (const auto &job : m_impl->jobs) {
    if (isTerminal(job->phase) || job->peer.empty()) {
      continue;
    }
    bool stillUsable = false;
    for (const auto &peer : m_impl->peers) {
      if (peer.name == job->peer) {
        stillUsable = job->mode == JobMode::Clipboard ? fileClipboardAvailable(m_impl->localCaps, peer.remoteCaps)
                                                      : jobTransferAvailable(m_impl->localCaps, peer.remoteCaps);
        break;
      }
    }
    if (!stillUsable) {
      lost.push_back(job->id);
    }
  }
  for (uint32_t id : lost) {
    if (Job *job = m_impl->findJob(id); job != nullptr) {
      m_impl->connectionLost(*job);
    }
  }
}

bool MSWindowsFileTransferManager::handlesJobs() const
{
  return m_impl->handlesJobs();
}

bool MSWindowsFileTransferManager::handlesPeerMessage(const Message &message) const
{
  if (isJobControlType(message.type)) {
    return true;
  }
  return m_impl->findJob(message.dragId) != nullptr;
}

bool MSWindowsFileTransferManager::onPeerMessage(const Message &message)
{
  if (!handlesPeerMessage(message)) {
    return false;
  }
  using enum Message::Type;
  if (isJobControlType(message.type)) {
    switch (message.type) {
    case JobOpen:
      m_impl->handleJobOpen(message);
      break;
    case JobAccept:
      m_impl->handleJobAccept(message);
      break;
    case JobState:
      m_impl->handleJobState(message);
      break;
    case JobCancel:
      m_impl->handleJobCancel(message);
      break;
    case JobPublish:
      m_impl->handleJobPublish(message);
      break;
    default:
      break;
    }
    return true;
  }
  Job *job = m_impl->findJob(message.dragId);
  if (job == nullptr) {
    return true;
  }
  if (job->outgoing) {
    m_impl->handleOutgoingData(*job, message);
  } else {
    m_impl->updateIncomingData(*job, message);
  }
  return true;
}

bool MSWindowsFileTransferManager::startInboxSend(const std::vector<fs::path> &paths)
{
  if (paths.empty() || !m_impl->handlesJobs()) {
    return false;
  }
  return m_impl->startOutgoing(paths, JobMode::Inbox, true);
}

void MSWindowsFileTransferManager::handleUiOperation(const QJsonObject &operation)
{
  const QString op = operation.value(QStringLiteral("op")).toString();
  const uint32_t id = static_cast<uint32_t>(operation.value(QStringLiteral("id")).toInteger());
  if (id == 0) {
    return;
  }
  Job *job = m_impl->findJob(id);
  if (job == nullptr) {
    return;
  }
  if (op == QStringLiteral("cancel")) {
    m_impl->cancelJobLocally(*job);
  } else if (op == QStringLiteral("openFolder")) {
    m_impl->openFolder(*job);
  } else if (op == QStringLiteral("publish")) {
    if (job->mode == JobMode::Clipboard && !job->outgoing && job->phase == Phase::Ready) {
      m_impl->publishIncomingClipboard(*job);
    }
  } else {
    LOG_WARN("unknown file transfer operation: %s", op.toUtf8().constData());
  }
}

void MSWindowsFileTransferManager::onClipboardChanged()
{
#ifdef Q_OS_WIN
  m_impl->releaseUnusedClipboardHolds();
  const UINT ownershipFormat = RegisterClipboardFormatW(L"Deskflow Ownership");
  if (IsClipboardFormatAvailable(ownershipFormat)) {
    return; // our own publication (or a text clipboard owned by Deskflow)
  }
  auto paths = readClipboardDropFiles();
  if (paths.empty()) {
    m_impl->lastClipboardPaths.clear();
    return;
  }
  std::vector<fs::path> existing;
  existing.reserve(paths.size());
  for (auto &path : paths) {
    std::error_code ec;
    if (path.is_absolute() && fs::exists(path, ec)) {
      existing.push_back(std::move(path));
    }
  }
  if (existing.empty() || existing == m_impl->lastClipboardPaths) {
    return;
  }
  m_impl->lastClipboardPaths = existing;
  if (!m_impl->startOutgoing(existing, JobMode::Clipboard)) {
    LOG_WARN("file clipboard: no single peer with file-clipboard support; copy not sent");
  }
#endif
}

fs::path MSWindowsFileTransferManager::inboxDir() const
{
  return m_impl->inbox;
}

void MSWindowsFileTransferManager::setTransferRootsForTests(const fs::path &inbox, const fs::path &staging)
{
  m_impl->inbox = inbox;
  m_impl->stagingRoot = staging;
}

QString MSWindowsFileTransferManager::statusSnapshotJson() const
{
  return QString::fromUtf8(QJsonDocument(m_impl->statusSnapshot).toJson(QJsonDocument::Compact));
}

QString MSWindowsFileTransferManager::jobsSnapshotJson() const
{
  return QString::fromUtf8(QJsonDocument(m_impl->jobsSnapshot).toJson(QJsonDocument::Compact));
}

bool MSWindowsFileTransferManager::hasActiveJobs() const
{
  for (const auto &job : m_impl->jobs) {
    // Ready is only waiting for the user to paste the already transferred files;
    // it does not own an in-flight transfer and must not block a role swap.
    if (job != nullptr && !isTerminal(job->phase) && job->phase != Phase::Ready) {
      return true;
    }
  }
  return false;
}
