/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "server/ClientProxy1_8.h"

#include <string>

//! Proxy for client implementing protocol version 1.9
/*!
1.9 adds dragging files and folders between the server and a client (kMsgDFileDrag*).
The client speaks first with kMsgDFileDragCaps once the handshake is done; this proxy
answers with the server's flags and only then sends file drag messages, and only the
ones the client said it understands: server to client drags to a client that can take
them, and the client to server messages (watch, hand-off, acks) to a client that set
kCapSource and kCapReverse.

It also adds the active computer notification (DACT), switch requests from the
client (DSWR) and the client platform announcement (DPLT).
*/
class ClientProxy1_9 : public ClientProxy1_8
{
public:
  ClientProxy1_9(const std::string &name, deskflow::IStream *adoptedStream, Server *server, IEventQueue *events);
  ~ClientProxy1_9() override = default;

  bool fileDragAvailable() const override;
  bool fileDragReverseAvailable() const override;
  uint32_t fileDragPeerCapabilities() const override;
  int fileDragProtocolMinor() const override;
  void fileDragSend(const deskflow::filedrag::Message &message) override;
  QList<deskflow::cursors::MonitorInfo> getMonitors() const override;
  void serverMonitorLayoutsChanged(const std::string &encoded) override;

  std::string getPlatform() const override;
  void activeComputerChanged(const std::string &active, const std::string &computers) override;
  void cursorLockChanged(bool locked) override;
  void cursorLockBlocked() override;
  void cursorArrival() override;
  void sendSwapInfo(uint32_t edges, const std::string &config) override;
  void roleSwapAccepted() override;
  void roleSwapInvite() override;

protected:
  bool parseHandshakeMessage(const uint8_t *code) override;
  bool parseMessage(const uint8_t *code) override;

private:
  //! Handle the messages added in 1.9; returns false if \p code isn't one of them.
  bool parseMessage1_9(const uint8_t *code);

  uint32_t m_peerCaps = deskflow::filedrag::kCapNone;
  uint32_t m_localCaps = deskflow::filedrag::kCapNone;
  bool m_sentCaps = false;
  std::string m_platform;
  QList<deskflow::cursors::MonitorInfo> m_monitors;
};
