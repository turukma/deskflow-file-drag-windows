/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025-2026 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "IpcClient.h"

#include <QObject>

namespace deskflow::gui::ipc {

class CoreIpcClient : public IpcClient
{
  Q_OBJECT

public:
  explicit CoreIpcClient(QObject *parent = nullptr);

  void sendStop();
  //! Sends one of the core's file-transfer UI commands with a base64url argument
  void sendFileTransferCommand(const QString &command, const QString &args);
  void sendSwitchTo(const QString &computer);
  void sendCursorMacro(const QString &encodedPayload);
  void requestActiveComputer();
  void requestMonitorLayouts();
  void requestCursorLock();
  void requestRoleSwap();
  void offerRoleSwap();

Q_SIGNALS:
  void commandReceived(const QString &command, const QString &args);

protected:
  void processCommand(const QString &command, const QStringList &parts) override;
};

} // namespace deskflow::gui::ipc
