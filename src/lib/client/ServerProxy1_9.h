/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "client/ServerProxy1_8.h"

#include <string>

//! Proxy for server implementing protocol version 1.9
/*!
1.9 adds dragging files and folders between the server and this client. Once the
handshake is complete the client announces what it can do (kMsgDFileDragCaps); the server
only sends file drag messages after that, and this proxy only sends the client to server
ones (offer, items, data) to a server that said it takes them.

It also adds the active computer notification (DACT), switch requests to the server
(DSWR) and the client platform announcement (DPLT).
*/
class ServerProxy1_9 : public ServerProxy1_8
{
public:
  ServerProxy1_9(Client *client, deskflow::IStream *stream, IEventQueue *events);
  ~ServerProxy1_9() override = default;

  void fileDragSend(const deskflow::filedrag::Message &message) override;
  uint32_t fileDragPeerCapabilities() const override;
  void requestSwitchToComputer(const std::string &computer) override;
  void requestCursorMacro(const std::string &payload) override;
  void requestRoleSwap(const std::string &hosts) override;

protected:
  ConnectionResult parseHandshakeMessage(const uint8_t *code) override;
  ConnectionResult parseMessage(const uint8_t *code) override;

private:
  ConnectionResult fileDragMessage(const uint8_t *code);

  //! Read a DACT message and pass it on to the client.
  void activeComputer(bool supported);

  //! Read a DSLK message and pass the lock state on to the GUI.
  void cursorLock(bool supported);
  void cursorLockBlocked();

  //! Read a DSWI message and pass it on to the client.
  void swapInfo(bool supported);
  //! Announce this computer's physical monitor rectangles to the server.
  void sendMonitorLayout();

  //! Handle the messages added in 1.9; returns false if \p code isn't one of them.
  bool parseMessage1_9(const uint8_t *code);

  uint32_t m_peerCaps = deskflow::filedrag::kCapNone;
  uint32_t m_localCaps = deskflow::filedrag::kCapNone;
  bool m_sentCaps = false;
  bool m_sentPlatform = false;
  bool m_sentMonitors = false;
};
