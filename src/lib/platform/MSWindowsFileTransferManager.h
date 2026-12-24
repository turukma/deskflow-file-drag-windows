/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "deskflow/FileDragTypes.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

/**
 * @brief Core-side owner of background file transfers and their status model.
 *
 * The Windows helper remains responsible for OLE drag-and-drop. This manager handles jobs
 * started without a mouse drag (SendTo, file clipboard), the Transfer Center snapshot and
 * the protocol capabilities that are only advertised when both sides understand them.
 * Its methods run on the core event thread; blocking work is kept off that thread.
 */
class MSWindowsFileTransferManager
{
public:
  using SendMessage = std::function<void(const deskflow::filedrag::Message &)>;

  MSWindowsFileTransferManager(bool primary, SendMessage sendMessage);
  ~MSWindowsFileTransferManager();

  MSWindowsFileTransferManager(const MSWindowsFileTransferManager &) = delete;
  MSWindowsFileTransferManager &operator=(const MSWindowsFileTransferManager &) = delete;

  //! Local capability flags (helper caps plus the manager's kCapJobs/kCapClipboardFiles)
  void setLocalCapabilities(uint32_t caps);
  //! Replaces the connected peer snapshot and emits an IPC update if it changed
  void setPeers(std::vector<deskflow::filedrag::FileTransferPeerInfo> peers);

  //! True once this manager can handle job control messages from a capable peer
  bool handlesJobs() const;

private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;
};
