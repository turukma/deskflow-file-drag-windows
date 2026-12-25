/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQueue>
#include <QTemporaryDir>
#include <QTest>

#include "base/Log.h"
#include "deskflow/FileDragSender.h"
#include "deskflow/FileTransferPipe.h"
#include "deskflow/ipc/CoreIpcServer.h"
#include "platform/MSWindowsFileTransferManager.h"

#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>

using namespace deskflow::filedrag;
namespace fs = std::filesystem;

namespace {

void writeFile(const fs::path &path, const std::string &data)
{
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
}

struct Link
{
  MSWindowsFileTransferManager *alice = nullptr;
  MSWindowsFileTransferManager *bob = nullptr;
  QQueue<Message> aliceToBob;
  QQueue<Message> bobToAlice;
};

QJsonArray jobsOf(const MSWindowsFileTransferManager &manager)
{
  return QJsonDocument::fromJson(manager.jobsSnapshotJson().toUtf8()).object().value(QStringLiteral("jobs")).toArray();
}

QString firstJobState(const MSWindowsFileTransferManager &manager)
{
  const auto jobs = jobsOf(manager);
  return jobs.isEmpty() ? QString() : jobs.at(0).toObject().value(QStringLiteral("state")).toString();
}

bool pumpUntil(Link &link, const std::function<bool()> &condition, int timeoutMs = 10000)
{
  QElapsedTimer timer;
  timer.start();
  while (!condition() && timer.elapsed() < timeoutMs) {
    if (!link.aliceToBob.isEmpty()) {
      const auto message = link.aliceToBob.dequeue();
      link.bob->onPeerMessage(message);
      continue;
    }
    if (!link.bobToAlice.isEmpty()) {
      const auto message = link.bobToAlice.dequeue();
      link.alice->onPeerMessage(message);
      continue;
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    QTest::qWait(5);
  }
  while (!link.aliceToBob.isEmpty()) {
    link.bob->onPeerMessage(link.aliceToBob.dequeue());
  }
  while (!link.bobToAlice.isEmpty()) {
    link.alice->onPeerMessage(link.bobToAlice.dequeue());
  }
  QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  return condition();
}

bool waitUntil(const std::function<bool()> &condition, int timeoutMs = 5000)
{
  QElapsedTimer timer;
  timer.start();
  while (!condition() && timer.elapsed() < timeoutMs) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    QTest::qWait(5);
  }
  return condition();
}

bool setClipboardDropForTest(const std::vector<fs::path> &paths)
{
  std::wstring names;
  for (const auto &path : paths) {
    names += path.wstring();
    names.push_back(L'\0');
  }
  names.push_back(L'\0');
  const size_t bytes = sizeof(DROPFILES) + names.size() * sizeof(wchar_t);
  HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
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
  bool opened = false;
  for (int attempt = 0; attempt < 20 && !opened; ++attempt) {
    opened = OpenClipboard(nullptr) != 0;
    if (!opened) {
      Sleep(10);
    }
  }
  if (!opened) {
    GlobalFree(memory);
    return false;
  }
  if (!EmptyClipboard()) {
    CloseClipboard();
    GlobalFree(memory);
    return false;
  }
  const bool ok = SetClipboardData(CF_HDROP, memory) != nullptr;
  if (!ok) {
    GlobalFree(memory);
  }
  CloseClipboard();
  return ok;
}

std::vector<fs::path> clipboardDropForTest()
{
  std::vector<fs::path> result;
  if (!IsClipboardFormatAvailable(CF_HDROP)) {
    return result;
  }
  bool opened = false;
  for (int attempt = 0; attempt < 20 && !opened; ++attempt) {
    opened = OpenClipboard(nullptr) != 0;
    if (!opened) {
      Sleep(10);
    }
  }
  if (!opened) {
    return result;
  }
  const HDROP drop = static_cast<HDROP>(GetClipboardData(CF_HDROP));
  if (drop != nullptr) {
    const UINT count = DragQueryFileW(drop, 0xFFFFFFFFu, nullptr, 0);
    for (UINT i = 0; i < count; ++i) {
      const UINT length = DragQueryFileW(drop, i, nullptr, 0);
      std::wstring name(length + 1, L'\0');
      DragQueryFileW(drop, i, name.data(), length + 1);
      name.resize(length);
      result.emplace_back(name);
    }
  }
  CloseClipboard();
  return result;
}

} // namespace

class FileTransferManagerTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void initTestCase();
  void sendToPipeStartsQueuedJob();
  void inboxTransferBetweenTwoManagers();
  void cancelRemovesPartialIncomingFiles();
  void incompatiblePeerIsRefused();
  void clipboardRoundTripStagesBeforePublishing();
  void managerLifecycleDoesNotLeakHandles();
  void cleanupTestCase();

private:
  Log m_log;
  std::unique_ptr<deskflow::core::ipc::CoreIpcServer> m_ipc;
};

void FileTransferManagerTests::initTestCase()
{
  qputenv("DESKFLOW_TEST_NO_SENDTO", "1");
  m_ipc = std::make_unique<deskflow::core::ipc::CoreIpcServer>(qApp);
}

void FileTransferManagerTests::sendToPipeStartsQueuedJob()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const fs::path root = fs::path(dir.path().toStdWString());
  const fs::path source = root / L"from-sendto.txt";
  writeFile(source, std::string(1234, 's'));

  std::vector<Message> outgoing;
  MSWindowsFileTransferManager manager(
      true, [&outgoing](const Message &message) { outgoing.push_back(message); }, nullptr
  );
  manager.setTransferRootsForTests(root / L"inbox", root / L"staging");
  manager.setLocalCapabilities(kCapJobs | kCapClipboardFiles);
  FileTransferPeerInfo peer;
  peer.name = "Peer";
  peer.protocolMinor = 9;
  peer.remoteCaps = kCapJobs | kCapClipboardFiles;
  peer.canSendToPeer = true;
  peer.canReceiveFromPeer = true;
  manager.setPeers({peer});

  const auto name = deskflow::filedrag::sendtopipe::pipeNameForUser();
  QVERIFY(!name.empty());
  HANDLE pipe = INVALID_HANDLE_VALUE;
  for (int attempt = 0; attempt < 100 && pipe == INVALID_HANDLE_VALUE; ++attempt) {
    pipe = CreateFileW(name.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
      Sleep(20);
    }
  }
  QVERIFY(pipe != INVALID_HANDLE_VALUE);
  const auto request = deskflow::filedrag::sendtopipe::encodeRequest({source.wstring()});
  QVERIFY(!request.empty());
  DWORD written = 0;
  QVERIFY(WriteFile(pipe, request.data(), static_cast<DWORD>(request.size()), &written, nullptr) != 0);
  QCOMPARE(static_cast<size_t>(written), request.size());
  CloseHandle(pipe);

  QVERIFY(waitUntil(
      [&] {
        return std::any_of(outgoing.begin(), outgoing.end(), [](const Message &message) {
          return message.type == Message::Type::JobOpen;
        });
      },
      8000
  ));
  const auto open = std::find_if(outgoing.begin(), outgoing.end(), [](const Message &message) {
    return message.type == Message::Type::JobOpen;
  });
  QVERIFY(open != outgoing.end());
  QCOMPARE(open->flags, static_cast<uint32_t>(JobMode::Inbox));
  QCOMPARE(open->index, 1u);
  QCOMPARE(open->size, static_cast<uint64_t>(1234));
  const auto jobs = jobsOf(manager);
  QVERIFY(!jobs.isEmpty());
  QCOMPARE(jobs.at(0).toObject().value(QStringLiteral("mode")).toString(), QStringLiteral("inbox"));
  QCOMPARE(jobs.at(0).toObject().value(QStringLiteral("peer")).toString(), QStringLiteral("Peer"));
}

void FileTransferManagerTests::inboxTransferBetweenTwoManagers()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const fs::path root = fs::path(dir.path().toStdWString());
  const fs::path source = root / L"source";
  writeFile(source / L"alpha.txt", std::string(200 * 1024, 'a'));
  writeFile(source / L"nested" / L"beta.bin", std::string(64 * 1024, 'b'));

  Link link;
  MSWindowsFileTransferManager alice(
      true, [&link](const Message &message) { link.aliceToBob.enqueue(message); }, nullptr
  );
  MSWindowsFileTransferManager bob(
      false, [&link](const Message &message) { link.bobToAlice.enqueue(message); }, nullptr
  );
  link.alice = &alice;
  link.bob = &bob;
  alice.setTransferRootsForTests(root / L"alice-inbox", root / L"alice-staging");
  bob.setTransferRootsForTests(root / L"bob-inbox", root / L"bob-staging");

  constexpr uint32_t caps = kCapSource | kCapDestination | kCapReverse | kCapJobs | kCapClipboardFiles;
  alice.setLocalCapabilities(caps);
  bob.setLocalCapabilities(caps);
  FileTransferPeerInfo bobPeer;
  bobPeer.name = "Bob";
  bobPeer.protocolMinor = 9;
  bobPeer.remoteCaps = caps;
  bobPeer.canSendToPeer = true;
  bobPeer.canReceiveFromPeer = true;
  alice.setPeers({bobPeer});
  FileTransferPeerInfo alicePeer = bobPeer;
  alicePeer.name = "Alice";
  bob.setPeers({alicePeer});

  QVERIFY(alice.handlesJobs());
  QVERIFY(alice.startInboxSend({source / L"alpha.txt", source / L"nested"}));
  QVERIFY(pumpUntil(link, [&] { return firstJobState(bob) == QStringLiteral("completed"); }));

  const auto alpha = root / L"bob-inbox" / L"alpha.txt";
  const auto beta = root / L"bob-inbox" / L"nested" / L"beta.bin";
  QVERIFY(fs::exists(alpha));
  QVERIFY(fs::exists(beta));
  QCOMPARE(fs::file_size(alpha), fs::file_size(source / L"alpha.txt"));
  QCOMPARE(fs::file_size(beta), fs::file_size(source / L"nested" / L"beta.bin"));
  QCOMPARE(firstJobState(alice), QStringLiteral("completed"));
  QCOMPARE(alice.inboxDir(), root / L"alice-inbox");
}

void FileTransferManagerTests::cancelRemovesPartialIncomingFiles()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const fs::path root = fs::path(dir.path().toStdWString());
  const fs::path source = root / L"big.bin";
  writeFile(source, std::string(4 * 1024 * 1024, 'x'));

  Link link;
  MSWindowsFileTransferManager alice(
      true, [&link](const Message &message) { link.aliceToBob.enqueue(message); }, nullptr
  );
  MSWindowsFileTransferManager bob(
      false, [&link](const Message &message) { link.bobToAlice.enqueue(message); }, nullptr
  );
  link.alice = &alice;
  link.bob = &bob;
  alice.setTransferRootsForTests(root / L"alice-inbox", root / L"alice-staging");
  bob.setTransferRootsForTests(root / L"bob-inbox", root / L"bob-staging");

  constexpr uint32_t caps = kCapJobs | kCapClipboardFiles;
  alice.setLocalCapabilities(caps);
  bob.setLocalCapabilities(caps);
  FileTransferPeerInfo bobPeer;
  bobPeer.name = "Bob";
  bobPeer.protocolMinor = 9;
  bobPeer.remoteCaps = caps;
  bobPeer.canSendToPeer = true;
  bobPeer.canReceiveFromPeer = true;
  alice.setPeers({bobPeer});
  FileTransferPeerInfo alicePeer = bobPeer;
  alicePeer.name = "Alice";
  bob.setPeers({alicePeer});

  QVERIFY(alice.startInboxSend({source}));
  QVERIFY(pumpUntil(link, [&] { return firstJobState(bob) == QStringLiteral("transferring"); }));

  const auto jobs = jobsOf(alice);
  QVERIFY(!jobs.isEmpty());
  const qint64 id = jobs.at(0).toObject().value(QStringLiteral("id")).toInteger();
  QVERIFY(id > 0);
  alice.handleUiOperation(QJsonObject{{QStringLiteral("op"), QStringLiteral("cancel")}, {QStringLiteral("id"), id}});
  QVERIFY(pumpUntil(link, [&] { return firstJobState(bob) == QStringLiteral("cancelled"); }));
  QCOMPARE(firstJobState(alice), QStringLiteral("cancelled"));
  QVERIFY(!fs::exists(root / L"bob-inbox" / L"big.bin"));
  std::error_code ec;
  QVERIFY(!fs::exists(root / L"bob-staging") || fs::is_empty(root / L"bob-staging", ec));
}

void FileTransferManagerTests::incompatiblePeerIsRefused()
{
  MSWindowsFileTransferManager manager(true, [](const Message &) {}, nullptr);
  manager.setLocalCapabilities(kCapJobs | kCapClipboardFiles);
  FileTransferPeerInfo oldPeer;
  oldPeer.name = "Old";
  oldPeer.protocolMinor = 9;
  oldPeer.remoteCaps = kCapSource | kCapDestination | kCapReverse;
  oldPeer.canSendToPeer = true;
  oldPeer.canReceiveFromPeer = true;
  manager.setPeers({oldPeer});
  QVERIFY(!manager.startInboxSend({fs::path(L"C:\\does-not-matter.txt")}));
}

void FileTransferManagerTests::clipboardRoundTripStagesBeforePublishing()
{
  if (!qEnvironmentVariableIsSet("DESKFLOW_TEST_CLIPBOARD")) {
    QSKIP("set DESKFLOW_TEST_CLIPBOARD=1 to run the test that uses the Windows clipboard");
  }
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const fs::path root = fs::path(dir.path().toStdWString());
  const fs::path source = root / L"original-name.txt";
  writeFile(source, std::string(4096, 'c'));
  QVERIFY(setClipboardDropForTest({source}));

  Link link;
  MSWindowsFileTransferManager alice(
      true, [&link](const Message &message) { link.aliceToBob.enqueue(message); }, nullptr
  );
  MSWindowsFileTransferManager bob(
      false, [&link](const Message &message) { link.bobToAlice.enqueue(message); }, nullptr
  );
  link.alice = &alice;
  link.bob = &bob;
  alice.setTransferRootsForTests(root / L"alice-inbox", root / L"alice-staging");
  bob.setTransferRootsForTests(root / L"bob-inbox", root / L"bob-staging");
  constexpr uint32_t caps = kCapJobs | kCapClipboardFiles;
  alice.setLocalCapabilities(caps);
  bob.setLocalCapabilities(caps);
  FileTransferPeerInfo bobPeer;
  bobPeer.name = "Bob";
  bobPeer.protocolMinor = 9;
  bobPeer.remoteCaps = caps;
  bobPeer.canSendToPeer = true;
  bobPeer.canReceiveFromPeer = true;
  alice.setPeers({bobPeer});
  FileTransferPeerInfo alicePeer = bobPeer;
  alicePeer.name = "Alice";
  bob.setPeers({alicePeer});

  alice.onClipboardChanged();
  QVERIFY(pumpUntil(link, [&] { return firstJobState(bob) == QStringLiteral("completed"); }));
  QCOMPARE(firstJobState(alice), QStringLiteral("completed"));
  const auto jobs = jobsOf(alice);
  QVERIFY(!jobs.isEmpty());
  QCOMPARE(jobs.at(0).toObject().value(QStringLiteral("mode")).toString(), QStringLiteral("clipboard"));

  const auto published = clipboardDropForTest();
  QCOMPARE(published.size(), static_cast<size_t>(1));
  QCOMPARE(published.front().filename().wstring(), source.filename().wstring());
  QVERIFY(published.front() != source);
  QCOMPARE(fs::file_size(published.front()), fs::file_size(source));
  QVERIFY(published.front().wstring().find(L"Deskflow Clipboard") != std::wstring::npos);
  QFile::remove(QString::fromStdWString(published.front().wstring()));
  if (OpenClipboard(nullptr)) {
    EmptyClipboard();
    CloseClipboard();
  }
}

void FileTransferManagerTests::managerLifecycleDoesNotLeakHandles()
{
  DWORD handles = 0;
  auto handleCount = [&] {
    handles = 0;
    GetProcessHandleCount(GetCurrentProcess(), &handles);
    return handles;
  };
  // Warm up lazily loaded libraries and Qt globals before taking the baseline.
  for (int i = 0; i < 20; ++i) {
    MSWindowsFileTransferManager warmup(false, [](const Message &) {}, nullptr);
    warmup.setLocalCapabilities(kCapJobs | kCapClipboardFiles);
  }
  QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  const DWORD before = handleCount();
  for (int i = 0; i < 25; ++i) {
    MSWindowsFileTransferManager manager(false, [](const Message &) {}, nullptr);
    manager.setLocalCapabilities(kCapJobs | kCapClipboardFiles);
    std::vector<FileTransferPeerInfo> peers(1);
    peers[0].name = "Peer";
    peers[0].protocolMinor = 9;
    peers[0].remoteCaps = kCapJobs | kCapClipboardFiles;
    manager.setPeers(peers);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  }
  QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  const DWORD after = handleCount();
  QVERIFY2(after <= before + 2, qPrintable(QStringLiteral("handles before=%1 after=%2").arg(before).arg(after)));
}

void FileTransferManagerTests::cleanupTestCase()
{
  m_ipc.reset();
}

QTEST_GUILESS_MAIN(FileTransferManagerTests)
#include "FileTransferManagerTests.moc"
