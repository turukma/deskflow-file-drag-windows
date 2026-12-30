/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "CoreIpc.h"

#include "CoreIpcServer.h"

#include <QMetaEnum>

void ipcSendToClient(const QString &command, const QString &args)
{
  // Queued because callers may not be on the main thread,
  // and QLocalSocket can only be written to from its owning thread.
  auto &server = deskflow::core::ipc::CoreIpcServer::instance();
  QMetaObject::invokeMethod(
      &server, [command, args] { deskflow::core::ipc::CoreIpcServer::instance().broadcastCommand(command, args); },
      Qt::QueuedConnection
  );
}

void ipcSendConnectionState(deskflow::core::ConnectionState state)
{
  const auto metaEnum = QMetaEnum::fromType<deskflow::core::ConnectionState>();
  ipcSendToClient(QStringLiteral("connectionState"), metaEnum.valueToKey(static_cast<int>(state)));
}

void ipcSendTransientToClient(const QString &command, const QString &args)
{
  auto &server = deskflow::core::ipc::CoreIpcServer::instance();
  QMetaObject::invokeMethod(
      &server,
      [command, args] { deskflow::core::ipc::CoreIpcServer::instance().broadcastTransientCommand(command, args); },
      Qt::QueuedConnection
  );
}

void ipcSendActiveComputer(const QString &active, const QString &computers)
{
  auto &server = deskflow::core::ipc::CoreIpcServer::instance();
  QMetaObject::invokeMethod(
      &server,
      [active, computers] { deskflow::core::ipc::CoreIpcServer::instance().setActiveComputer(active, computers); },
      Qt::QueuedConnection
  );
}

void ipcSendMonitorLayouts(const QString &encoded)
{
  auto &server = deskflow::core::ipc::CoreIpcServer::instance();
  QMetaObject::invokeMethod(
      &server, [encoded] { deskflow::core::ipc::CoreIpcServer::instance().setMonitorLayouts(encoded); },
      Qt::QueuedConnection
  );
}

void ipcSendCursorLock(bool locked)
{
  auto &server = deskflow::core::ipc::CoreIpcServer::instance();
  QMetaObject::invokeMethod(
      &server, [locked] { deskflow::core::ipc::CoreIpcServer::instance().setCursorLocked(locked); },
      Qt::QueuedConnection
  );
}
