/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "deskflow/FileDragTypes.h"

#include <QObject>
#include <QString>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

class QJsonObject;

/**
 * @brief Core-side owner of background file transfers and the Transfer Center model.
 *
 * The Windows helper remains responsible for OLE drag-and-drop. This manager handles jobs
 * started without a mouse drag (SendTo, file clipboard), reusing the existing file-drag
 * sender/staging data plane with a job id as its stream id. Its methods run on the core
 * event thread; disk scanning and file I/O are kept off that thread where it matters.
 */
class MSWindowsFileTransferManager : public QObject
{
  Q_OBJECT

public:
  using SendMessage = std::function<void(const deskflow::filedrag::Message &)>;

  MSWindowsFileTransferManager(bool primary, SendMessage sendMessage, void *windowHandle, QObject *parent = nullptr);
  ~MSWindowsFileTransferManager() override;

  MSWindowsFileTransferManager(const MSWindowsFileTransferManager &) = delete;
  MSWindowsFileTransferManager &operator=(const MSWindowsFileTransferManager &) = delete;

  //! Local capability flags (helper caps plus this manager's kCapJobs/kCapClipboardFiles)
  void setLocalCapabilities(uint32_t caps);
  //! Replaces the connected peer snapshot and emits an IPC update if it changed
  void setPeers(std::vector<deskflow::filedrag::FileTransferPeerInfo> peers);

  //! True once this manager advertises kCapJobs
  bool handlesJobs() const;
  //! True if a message from a peer belongs to the job engine, not to the mouse drag
  bool handlesPeerMessage(const deskflow::filedrag::Message &message) const;
  //! Handles a job control/data message; returns false when it is a mouse drag message
  bool onPeerMessage(const deskflow::filedrag::Message &message);

  //! Queue a SendTo-style transfer to the only eligible peer (or the active one)
  bool startInboxSend(const std::vector<std::filesystem::path> &paths);

  //! GUI operation: cancel / openFolder / publish, with JSON {op, id}
  void handleUiOperation(const QJsonObject &operation);

  //! Called by the Windows computer on WM_CLIPBOARDUPDATE (external file copy detection)
  void onClipboardChanged();

  //! Where accepted SendTo files are stored. The user's Downloads/Deskflow by default.
  std::filesystem::path inboxDir() const;

  //! Test seam: use another folder and staging root instead of the user's profile.
  void setTransferRootsForTests(const std::filesystem::path &inbox, const std::filesystem::path &staging);

  //! Latest snapshots in the same JSON shape the GUI receives (useful for diagnostics/tests)
  QString statusSnapshotJson() const;
  QString jobsSnapshotJson() const;
  //! True while any background file transfer is not in a terminal state
  bool hasActiveJobs() const;

private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;
};
