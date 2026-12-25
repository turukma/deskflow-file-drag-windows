/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "client/ServerProxy1_9.h"

#include "base/Log.h"
#include "client/Client.h"
#include "deskflow/ActiveComputer.h"
#include "deskflow/FileDragCodec.h"
#include "deskflow/FileDragProtocol.h"
#include "deskflow/ProtocolTypes.h"
#include "deskflow/ProtocolUtil.h"

#include <cstring>

using namespace deskflow::filedrag;

ServerProxy1_9::ServerProxy1_9(Client *client, deskflow::IStream *stream, IEventQueue *events)
    : ServerProxy1_8(client, stream, events)
{
  // do nothing. the platform can't be sent here: the hello back hasn't gone out yet.
}

void ServerProxy1_9::fileDragSend(const Message &message)
{
  if (!m_sentCaps) {
    return;
  }
  if (isJobControlType(message.type)) {
    if (!jobTransferAvailable(getClient()->fileDragCapabilities(), m_peerCaps)) {
      return;
    }
    writeMessage(getStream(), message);
    return;
  }
  switch (message.type) {
    using enum Message::Type;
  case Offer:
  case Icon:
  case Begin:
  case FileStart:
  case Chunk:
  case FileEnd:
    // client to server drags: only to a server that said it takes them (older ones hang up)
    if (!reverseDragAvailable(m_peerCaps, getClient()->fileDragCapabilities())) {
      return;
    }
    break;
  default:
    break;
  }
  LOG_VERBOSE(
      "send file drag %s drag=%u seq=%u reason=%d", messageTypeName(message.type), message.dragId, message.seq,
      static_cast<int>(message.reason)
  );
  writeMessage(getStream(), message);
}

uint32_t ServerProxy1_9::fileDragPeerCapabilities() const
{
  return m_peerCaps;
}

void ServerProxy1_9::requestSwitchToComputer(const std::string &computer)
{
  LOG_DEBUG("asking server to switch to \"%s\"", computer.c_str());
  ProtocolUtil::writef(getStream(), kMsgDSwitchRequest, &computer);
}

void ServerProxy1_9::requestRoleSwap(const std::string &hosts)
{
  if (!roleSwapAvailable(m_localCaps, m_peerCaps)) {
    LOG_WARN("can't request a role swap: the server does not support it");
    return;
  }
  LOG_INFO("asking the server to swap roles");
  ProtocolUtil::writef(getStream(), kMsgDSwapRequest, &hosts);
}

ServerProxy::ConnectionResult ServerProxy1_9::parseHandshakeMessage(const uint8_t *code)
{
  if (parseMessage1_9(code)) {
    return ConnectionResult::Okay;
  }

  const bool completesHandshake = memcmp(code, kMsgDSetOptions, 4) == 0;
  const auto result = ServerProxy1_8::parseHandshakeMessage(code);
  if (completesHandshake && result == ConnectionResult::Okay && !m_sentCaps) {
    // speak first: a server that uses 1.9 for something else just ignores this
    m_sentCaps = true;
    const auto caps = getClient()->fileDragCapabilities();
    m_localCaps = caps;
    LOG_INFO("file drag capabilities sent to the server: 0x%x", caps);
    writeMessage(getStream(), Message::caps(caps));
  }
  return result;
}

ServerProxy::ConnectionResult ServerProxy1_9::parseMessage(const uint8_t *code)
{
  if (isFileDragCode(code)) {
    return fileDragMessage(code);
  }
  if (parseMessage1_9(code)) {
    return ConnectionResult::Okay;
  }
  return ServerProxy1_8::parseMessage(code);
}

ServerProxy::ConnectionResult ServerProxy1_9::fileDragMessage(const uint8_t *code)
{
  Message message;
  std::string error;
  if (!readMessage(getStream(), code, message, &error)) {
    if (message.type == Message::Type::Begin && message.dragId != 0) {
      // well formed but refused (unsafe path, bad list): cancel just this drag
      LOG_WARN("refusing file drag %u: %s", message.dragId, error.c_str());
      fileDragSend(Message::cancel(message.dragId, CancelReason::Invalid));
      return ConnectionResult::Okay;
    }
    LOG_ERR("bad file drag message from server: %s", error.c_str());
    return ConnectionResult::Unknown;
  }

  switch (message.type) {
    using enum Message::Type;
  case Caps:
    m_peerCaps = message.flags;
    LOG_INFO(
        "server file drag capabilities: 0x%x (file drags from this computer to the server: %s)", m_peerCaps,
        reverseDragAvailable(m_peerCaps, getClient()->fileDragCapabilities()) ? "yes" : "no"
    );
    getClient()->fileTransferCapsChanged();
    if (!m_sentPlatform && roleSwapAvailable(m_localCaps, m_peerCaps)) {
      m_sentPlatform = true;
      const auto platform = deskflow::localPlatformName();
      ProtocolUtil::writef(getStream(), kMsgDPlatform, &platform);
    }
    return ConnectionResult::Okay;

  case Chunk:
    // file data keeps the connection alive as much as a keep-alive does
    resetKeepAliveAlarm();
    [[fallthrough]];
  case Icon:
  case Begin:
  case FileStart:
  case FileEnd:
  case Cancel:
    getClient()->fileDragReceive(message);
    return ConnectionResult::Okay;

  case Ack:
    resetKeepAliveAlarm();
    [[fallthrough]];
  case Watch:
  case HandOff:
  case Dropped:
  case Finished:
    // client to server drags (a server only sends these to a client that set kCapReverse)
    getClient()->fileDragReceive(message);
    return ConnectionResult::Okay;

  case JobOpen:
  case JobAccept:
  case JobState:
  case JobCancel:
  case JobPublish:
    if (!jobTransferAvailable(m_peerCaps, getClient()->fileDragCapabilities())) {
      LOG_WARN("unexpected file transfer %s from server", messageTypeName(message.type));
      return ConnectionResult::Okay;
    }
    getClient()->fileDragReceive(message);
    return ConnectionResult::Okay;

  default:
    LOG_WARN("unexpected file drag %s from server", messageTypeName(message.type));
    return ConnectionResult::Okay;
  }
}

bool ServerProxy1_9::parseMessage1_9(const uint8_t *code)
{
  const bool roleSwapSupported = roleSwapAvailable(m_localCaps, m_peerCaps);
  const bool cursorLockSupported = cursorLockAvailable(m_localCaps, m_peerCaps);
  const bool cursorBubbleSupported = cursorBubbleAvailable(m_localCaps, m_peerCaps);
  if (memcmp(code, kMsgDActiveComputer, 4) == 0) {
    if (!roleSwapSupported) {
      return true;
    }
    activeComputer();
    return true;
  }
  if (memcmp(code, kMsgDSwapInfo, 4) == 0) {
    if (!roleSwapSupported) {
      return true;
    }
    swapInfo();
    return true;
  }
  if (memcmp(code, kMsgDCursorLock, 4) == 0) {
    if (!cursorLockSupported) {
      return true;
    }
    cursorLock();
    return true;
  }
  if (memcmp(code, kMsgDCursorBubble, 4) == 0) {
    if (!cursorBubbleSupported) {
      return true;
    }
    cursorLockBlocked();
    return true;
  }
  if (memcmp(code, kMsgDSwapGo, 4) == 0) {
    if (!roleSwapSupported) {
      return true;
    }
    LOG_INFO("server accepted the role swap");
    getClient()->roleSwapAccepted();
    return true;
  }
  if (memcmp(code, kMsgDSwapInvite, 4) == 0) {
    if (!roleSwapSupported) {
      return true;
    }
    LOG_INFO("server invited this computer to take control");
    getClient()->roleSwapInvited();
    return true;
  }
  return false;
}

void ServerProxy1_9::swapInfo()
{
  uint8_t edges = 0;
  std::string config;
  ProtocolUtil::readf(getStream(), kMsgDSwapInfo + 4, &edges, &config);
  LOG_DEBUG("recv swap info: edges=0x%02x", edges);
  getClient()->swapInfoReceived(edges, config);
}

void ServerProxy1_9::activeComputer()
{
  std::string active;
  std::string computers;
  ProtocolUtil::readf(getStream(), kMsgDActiveComputer + 4, &active, &computers);
  LOG_DEBUG("recv active computer: %s (%s)", active.c_str(), computers.c_str());
  getClient()->activeComputerChanged(active, computers);
}

void ServerProxy1_9::cursorLock()
{
  uint8_t locked = 0;
  ProtocolUtil::readf(getStream(), kMsgDCursorLock + 4, &locked);
  LOG_DEBUG("recv cursor lock: %s", locked != 0 ? "locked" : "unlocked");
  getClient()->cursorLockChanged(locked != 0);
}

void ServerProxy1_9::cursorLockBlocked()
{
  LOG_DEBUG("recv Scroll Lock block bubble");
  getClient()->cursorLockBlocked();
}
