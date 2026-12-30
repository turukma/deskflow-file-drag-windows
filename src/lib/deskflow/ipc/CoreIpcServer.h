/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025-2026 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "IpcServer.h"

#include <QJsonObject>
#include <QObject>
#include <QSet>

#include <functional>

class QLocalSocket;

namespace deskflow::core::ipc {

class CoreIpcServer : public IpcServer
{
  Q_OBJECT

public:
  explicit CoreIpcServer(QObject *parent);

  static CoreIpcServer &instance();
  //! Handler for GUI file-transfer operations (cancel/open/publish). Set by the platform
  //! computer, which is the only object owning the transfer manager.
  static void setFileTransferHandler(std::function<void(const QJsonObject &)> handler);

  /**
   * Remember and broadcast the active computer, so a gui that connects later
   * can ask for it with `getActiveComputer`.
   */
  void setActiveComputer(const QString &active, const QString &computers);
  void setMonitorLayouts(const QString &encoded);
  void setCursorLocked(bool locked);

Q_SIGNALS:
  void switchToComputerRequested(const QString &computer);
  void cursorMacroRequested(const QString &encodedPayload);
  void roleSwapRequested();
  void roleSwapOfferRequested();

private:
  void processCommand(QLocalSocket *clientSocket, const QString &command, const QStringList &parts) override;

  QString activeComputerMessage() const;
  QString monitorLayoutsMessage() const;
  QString cursorLockMessage() const;

  QString m_activeComputer;
  QString m_computers;
  QString m_monitorLayouts;
  bool m_cursorLocked = false;
};

} // namespace deskflow::core::ipc
