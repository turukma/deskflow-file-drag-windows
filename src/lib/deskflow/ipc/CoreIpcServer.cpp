/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025-2026 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "CoreIpcServer.h"

#include "base/Log.h"
#include "common/Constants.h"

#include <QJsonDocument>
#include <QJsonParseError>
#include <QLocalSocket>

namespace deskflow::core::ipc {

static CoreIpcServer *s_instance = nullptr;
static std::function<void(const QJsonObject &)> s_fileTransferHandler;

CoreIpcServer::CoreIpcServer(QObject *parent) : IpcServer(parent, kCoreIpcName, QStringLiteral("core"))
{
  assert(s_instance == nullptr);
  s_instance = this;
}

CoreIpcServer &CoreIpcServer::instance()
{
  assert(s_instance != nullptr);
  return *s_instance;
}

void CoreIpcServer::setFileTransferHandler(std::function<void(const QJsonObject &)> handler)
{
  s_fileTransferHandler = std::move(handler);
}

void CoreIpcServer::processCommand(QLocalSocket *clientSocket, const QString &command, const QStringList &parts)
{
  if (command == QStringLiteral("stop")) {
    LOG_DEBUG("core ipc server got stop message");
    writeToClientSocket(clientSocket, QStringLiteral("ok"));
    broadcastCommand(QStringLiteral("bye"));
    Q_EMIT stopProcessRequested();
    return;
  }
  if (command == QStringLiteral("filedrag-op")) {
    if (parts.size() < 2) {
      LOG_WARN("file transfer operation without a payload");
      return;
    }
    const auto bytes = QByteArray::fromBase64(parts.at(1).toLatin1(), QByteArray::Base64UrlEncoding);
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
      LOG_WARN("file transfer operation has invalid JSON: %s", error.errorString().toUtf8().constData());
      writeToClientSocket(clientSocket, QStringLiteral("error=bad-file-transfer-operation"));
      return;
    }
    if (s_fileTransferHandler) {
      s_fileTransferHandler(document.object());
    } else {
      LOG_DEBUG("file transfer operation ignored: Windows transfer manager is not available");
    }
    return;
  }
  if (command == QStringLiteral("switchTo")) {
    if (parts.size() < 2 || parts.at(1).isEmpty()) {
      LOG_WARN("core ipc server got switchTo without a computer name");
      return;
    }
    LOG_DEBUG("core ipc server got switch request: %s", parts.at(1).toUtf8().constData());
    Q_EMIT switchToComputerRequested(parts.at(1));
    return;
  }
  if (command == QStringLiteral("getActiveComputer")) {
    writeToClientSocket(clientSocket, activeComputerMessage());
    return;
  }
  if (command == QStringLiteral("getMonitorLayouts")) {
    writeToClientSocket(clientSocket, monitorLayoutsMessage());
    return;
  }
  if (command == QStringLiteral("runMacro")) {
    if (parts.size() < 2 || parts.at(1).isEmpty()) {
      LOG_WARN("core ipc server got runMacro without a payload");
      return;
    }
    LOG_DEBUG("core ipc server got a click macro request");
    Q_EMIT cursorMacroRequested(parts.at(1));
    return;
  }
  if (command == QStringLiteral("getCursorLock")) {
    writeToClientSocket(clientSocket, cursorLockMessage());
    return;
  }
  if (command == QStringLiteral("roleSwapRequest")) {
    LOG_DEBUG("core ipc server got role swap request");
    Q_EMIT roleSwapRequested();
    return;
  }
  if (command == QStringLiteral("offerRoleSwap")) {
    LOG_DEBUG("core ipc server got role swap offer");
    Q_EMIT roleSwapOfferRequested();
    return;
  }
  LOG_WARN("core ipc server got unknown command: %s", command.toUtf8().constData());
}

void CoreIpcServer::setActiveComputer(const QString &active, const QString &computers)
{
  m_activeComputer = active;
  m_computers = computers;
  const auto message = activeComputerMessage();
  const auto equals = message.indexOf('=');
  broadcastCommand(message.left(equals), message.mid(equals + 1));
}

void CoreIpcServer::setMonitorLayouts(const QString &encoded)
{
  if (m_monitorLayouts == encoded) {
    return;
  }
  m_monitorLayouts = encoded;
  broadcastCommand(QStringLiteral("monitorLayouts"), encoded);
}

QString CoreIpcServer::activeComputerMessage() const
{
  // "activeComputer=<active>;<name|platform>,<name|platform>"
  return QStringLiteral("activeComputer=%1;%2").arg(m_activeComputer, m_computers);
}

QString CoreIpcServer::monitorLayoutsMessage() const
{
  return QStringLiteral("monitorLayouts=%1").arg(m_monitorLayouts);
}

void CoreIpcServer::setCursorLocked(bool locked)
{
  if (m_cursorLocked == locked) {
    return;
  }
  m_cursorLocked = locked;
  broadcastTransientCommand(QStringLiteral("cursorLock"), locked ? QStringLiteral("1") : QStringLiteral("0"));
}

QString CoreIpcServer::cursorLockMessage() const
{
  return QStringLiteral("cursorLock=%1").arg(m_cursorLocked ? QStringLiteral("1") : QStringLiteral("0"));
}

} // namespace deskflow::core::ipc
