/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025-2026 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "CoreIpcClient.h"

#include "common/Constants.h"

#include <QString>

namespace deskflow::gui::ipc {

CoreIpcClient::CoreIpcClient(QObject *parent) : IpcClient(parent, kCoreIpcName, QStringLiteral("core"))
{
  // do nothing
}

void CoreIpcClient::sendStop()
{
  sendMessage(QStringLiteral("stop"));
}

void CoreIpcClient::sendFileTransferCommand(const QString &command, const QString &args)
{
  sendMessage(args.isEmpty() ? command : QStringLiteral("%1=%2").arg(command, args));
}

void CoreIpcClient::sendSwitchTo(const QString &computer)
{
  sendMessage(QStringLiteral("switchTo=%1").arg(computer));
}

void CoreIpcClient::sendCursorMacro(const QString &encodedPayload)
{
  sendMessage(QStringLiteral("runMacro=%1").arg(encodedPayload));
}

void CoreIpcClient::requestActiveComputer()
{
  sendMessage(QStringLiteral("getActiveComputer"));
}

void CoreIpcClient::requestMonitorLayouts()
{
  sendMessage(QStringLiteral("getMonitorLayouts"));
}

void CoreIpcClient::requestCursorLock()
{
  sendMessage(QStringLiteral("getCursorLock"));
}

void CoreIpcClient::requestRoleSwap()
{
  sendMessage(QStringLiteral("roleSwapRequest"));
}

void CoreIpcClient::offerRoleSwap()
{
  sendMessage(QStringLiteral("offerRoleSwap"));
}

void CoreIpcClient::processCommand(const QString &command, const QStringList &parts)
{
  const auto args = parts.size() >= 2 ? parts.at(1) : QString();
  Q_EMIT commandReceived(command, args);
}

} // namespace deskflow::gui::ipc
