/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "server/ClientProxy1_9.h"

#include "base/Log.h"
#include "common/MonitorLayout.h"
#include "deskflow/FileDragCodec.h"
#include "deskflow/FileDragProtocol.h"
#include "deskflow/ProtocolTypes.h"
#include "deskflow/ProtocolUtil.h"
#include "server/Server.h"

#include <QJsonDocument>
#include <cstring>

using namespace deskflow::filedrag;

ClientProxy1_9::ClientProxy1_9(
    const std::string &name, deskflow::IStream *adoptedStream, Server *server, IEventQueue *events
)
    : ClientProxy1_8(name, adoptedStream, server, events)
{
  // nothing is sent here: the client announces its file drag support first
}

bool ClientProxy1_9::fileDragAvailable() const
{
  return (m_peerCaps & kCapDestination) != 0 && m_sentCaps && (m_server->fileDragLocalCapabilities() & kCapSource) != 0;
}

bool ClientProxy1_9::fileDragReverseAvailable() const
{
  return m_sentCaps && reverseDragAvailable(m_server->fileDragLocalCapabilities(), m_peerCaps);
}

uint32_t ClientProxy1_9::fileDragPeerCapabilities() const
{
  return m_peerCaps;
}

int ClientProxy1_9::fileDragProtocolMinor() const
{
  return 9;
}

void ClientProxy1_9::fileDragSend(const Message &message)
{
  bool allowed = false;
  switch (message.type) {
    using enum Message::Type;
  case Caps:
    allowed = true;
    break;
  case Watch:
  case HandOff:
  case Ack:
  case Dropped:
  case Finished:
    // only a client that sends file drags here gets these (older ones would hang up)
    allowed = fileDragReverseAvailable();
    break;
  case JobOpen:
  case JobAccept:
  case JobState:
  case JobCancel:
  case JobPublish:
    allowed = m_sentCaps && jobTransferAvailable(m_server->fileDragLocalCapabilities(), m_peerCaps);
    break;
  case Cancel:
    allowed = fileDragAvailable() || fileDragReverseAvailable();
    break;
  default:
    allowed = fileDragAvailable();
    break;
  }
  if (!allowed) {
    return;
  }
  LOG_VERBOSE(
      "send file drag %s to \"%s\" drag=%u index=%u seq=%u", messageTypeName(message.type), getName().c_str(),
      message.dragId, message.index, message.seq
  );
  writeMessage(getStream(), message);
}

std::string ClientProxy1_9::getPlatform() const
{
  return m_platform;
}

QList<deskflow::cursors::MonitorInfo> ClientProxy1_9::getMonitors() const
{
  return m_monitors;
}

void ClientProxy1_9::serverMonitorLayoutsChanged(const std::string &encoded)
{
  if (!m_sentCaps || !deskflow::filedrag::monitorLayoutAvailable(m_server->fileDragLocalCapabilities(), m_peerCaps)) {
    return;
  }
  ProtocolUtil::writef(getStream(), kMsgDServerMonitors, &encoded);
}

void ClientProxy1_9::activeComputerChanged(const std::string &active, const std::string &computers)
{
  if (!m_sentCaps || !roleSwapAvailable(m_localCaps, m_peerCaps)) {
    return;
  }
  LOG_DEBUG("send active computer to \"%s\": active=%s", getName().c_str(), active.c_str());
  ProtocolUtil::writef(getStream(), kMsgDActiveComputer, &active, &computers);
}

void ClientProxy1_9::cursorLockChanged(bool locked)
{
  if (!m_sentCaps || !cursorLockAvailable(m_localCaps, m_peerCaps)) {
    return;
  }
  LOG_DEBUG("send cursor lock to \"%s\": %s", getName().c_str(), locked ? "locked" : "unlocked");
  ProtocolUtil::writef(getStream(), kMsgDCursorLock, static_cast<uint8_t>(locked ? 1 : 0));
}

void ClientProxy1_9::cursorLockBlocked()
{
  if (!m_sentCaps || !cursorBubbleAvailable(m_localCaps, m_peerCaps)) {
    return;
  }
  LOG_DEBUG("send Scroll Lock block bubble to \"%s\"", getName().c_str());
  ProtocolUtil::writef(getStream(), kMsgDCursorBubble);
}

void ClientProxy1_9::cursorArrival()
{
  if (!m_sentCaps || !cursorArrivalAvailable(m_localCaps, m_peerCaps)) {
    return;
  }
  LOG_DEBUG("send cursor arrival effect to \"%s\"", getName().c_str());
  ProtocolUtil::writef(getStream(), kMsgDCursorArrival);
}

void ClientProxy1_9::sendSwapInfo(uint32_t edges, const std::string &config)
{
  if (!m_sentCaps || !roleSwapAvailable(m_localCaps, m_peerCaps)) {
    return;
  }
  LOG_DEBUG("send swap info to \"%s\": edges=0x%02x", getName().c_str(), edges);
  ProtocolUtil::writef(getStream(), kMsgDSwapInfo, static_cast<uint8_t>(edges), &config);
}

void ClientProxy1_9::roleSwapAccepted()
{
  if (!m_sentCaps || !roleSwapAvailable(m_localCaps, m_peerCaps)) {
    return;
  }
  LOG_DEBUG("send swap go to \"%s\"", getName().c_str());
  ProtocolUtil::writef(getStream(), kMsgDSwapGo);
}

void ClientProxy1_9::roleSwapInvite()
{
  if (!m_sentCaps || !roleSwapAvailable(m_localCaps, m_peerCaps)) {
    return;
  }
  LOG_DEBUG("invite \"%s\" to take over as server", getName().c_str());
  ProtocolUtil::writef(getStream(), kMsgDSwapInvite);
}

bool ClientProxy1_9::parseHandshakeMessage(const uint8_t *code)
{
  return parseMessage1_9(code) || ClientProxy1_8::parseHandshakeMessage(code);
}

bool ClientProxy1_9::parseMessage(const uint8_t *code)
{
  if (isFileDragCode(code)) {
    Message message;
    std::string error;
    if (!readMessage(getStream(), code, message, &error)) {
      if (message.type == Message::Type::Begin && message.dragId != 0) {
        // well formed but refused (unsafe path, bad list): cancel just this drag
        LOG_WARN("refusing file drag %u from \"%s\": %s", message.dragId, getName().c_str(), error.c_str());
        fileDragSend(Message::cancel(message.dragId, CancelReason::Invalid));
        m_server->onFileDragMessage(this, Message::cancel(message.dragId, CancelReason::Invalid));
        return true;
      }
      LOG_ERR("bad file drag message from \"%s\": %s", getName().c_str(), error.c_str());
      return false;
    }

    switch (message.type) {
      using enum Message::Type;
    case Caps: {
      m_peerCaps = message.flags;
      if (!m_sentCaps) {
        m_localCaps = m_server->fileDragLocalCapabilities();
        m_sentCaps = true;
        writeMessage(getStream(), Message::caps(m_localCaps));
      }
      // once per connection; says at a glance which way files can be dragged
      LOG_INFO(
          "client \"%s\" %s file drags from here and %s send file drags here (capabilities 0x%x)", getName().c_str(),
          (m_peerCaps & kCapDestination) != 0 ? "can receive" : "cannot receive",
          fileDragReverseAvailable() ? "can" : "cannot", m_peerCaps
      );
      m_server->fileTransferPeerCapsChanged();
      if (roleSwapAvailable(m_localCaps, m_peerCaps)) {
        m_server->sendSwapInfo(this);
        m_server->notifyActiveComputer();
      }
      // Cursor-lock warnings have their own capability bit and also work in Off.
      m_server->notifyCursorLockChanged();
      return true;
    }

    case Ack:
    case Cancel:
    case Dropped:
    case Finished:
      m_server->onFileDragMessage(this, message);
      return true;

    case JobOpen:
    case JobAccept:
    case JobState:
    case JobCancel:
    case JobPublish:
      if (!jobTransferAvailable(m_server->fileDragLocalCapabilities(), m_peerCaps)) {
        LOG_WARN("unexpected file transfer %s from \"%s\"", messageTypeName(message.type), getName().c_str());
        return true;
      }
      m_server->onFileDragMessage(this, message);
      return true;

    case Offer:
    case Icon:
    case Begin:
    case FileStart:
    case Chunk:
    case FileEnd:
      if (!fileDragReverseAvailable()) {
        LOG_WARN("unexpected file drag %s from \"%s\"", messageTypeName(message.type), getName().c_str());
        return true;
      }
      m_server->onFileDragMessage(this, message);
      return true;

    default:
      // watch and hand-off only travel from the server to the client
      LOG_WARN("unexpected file drag %s from \"%s\"", messageTypeName(message.type), getName().c_str());
      return true;
    }
  }
  return parseMessage1_9(code) || ClientProxy1_8::parseMessage(code);
}

bool ClientProxy1_9::parseMessage1_9(const uint8_t *code)
{
  if (memcmp(code, kMsgDPlatform, 4) == 0) {
    std::string platform;
    if (!ProtocolUtil::readf(getStream(), kMsgDPlatform + 4, &platform)) {
      return false;
    }
    LOG_DEBUG("client \"%s\" platform: %s", getName().c_str(), platform.c_str());
    m_platform = platform;
    if (auto *server = getServer(); server != nullptr) {
      // the platform is part of the computer list, so resend it
      server->notifyActiveComputer();
    }
    return true;
  }

  if (memcmp(code, kMsgDMonitorLayout, 4) == 0) {
    std::string payload;
    if (!ProtocolUtil::readf(getStream(), kMsgDMonitorLayout + 4, &payload)) {
      return false;
    }
    if (!m_sentCaps || !deskflow::filedrag::monitorLayoutAvailable(m_localCaps, m_peerCaps)) {
      LOG_WARN("client \"%s\" sent a monitor layout without the required capability", getName().c_str());
      return true;
    }
    const auto document = QJsonDocument::fromJson(QByteArray::fromStdString(payload));
    if (!document.isObject()) {
      LOG_WARN("client \"%s\" sent an unreadable monitor layout", getName().c_str());
      return true;
    }
    m_monitors = deskflow::cursors::monitorLayoutFromJson(document.object());
    LOG_INFO("client \"%s\" reported %d monitor(s)", getName().c_str(), static_cast<int>(m_monitors.size()));
    if (auto *server = getServer(); server != nullptr) {
      server->notifyMonitorLayouts();
    }
    return true;
  }

  if (memcmp(code, kMsgDSwitchRequest, 4) == 0) {
    std::string computer;
    if (!ProtocolUtil::readf(getStream(), kMsgDSwitchRequest + 4, &computer)) {
      return false;
    }
    LOG_INFO("client \"%s\" asked to switch to \"%s\"", getName().c_str(), computer.c_str());
    if (auto *server = getServer(); server != nullptr) {
      server->switchToComputerByName(computer);
    }
    return true;
  }

  if (memcmp(code, kMsgDSwapRequest, 4) == 0) {
    std::string hosts;
    if (!ProtocolUtil::readf(getStream(), kMsgDSwapRequest + 4, &hosts)) {
      return false;
    }
    LOG_INFO("client \"%s\" asked to take over as server", getName().c_str());
    if (auto *server = getServer(); server != nullptr) {
      server->handleRoleSwapRequest(this, hosts);
    }
    return true;
  }

  if (memcmp(code, kMsgDCursorMacro, 4) == 0) {
    std::string payload;
    if (!ProtocolUtil::readf(getStream(), kMsgDCursorMacro + 4, &payload)) {
      return false;
    }
    if (!m_sentCaps || !deskflow::filedrag::cursorMacroAvailable(m_localCaps, m_peerCaps)) {
      LOG_WARN("client \"%s\" sent a cursor macro without the required capability", getName().c_str());
      return true;
    }
    LOG_INFO("client \"%s\" asked to run a cursor macro", getName().c_str());
    if (auto *server = getServer(); server != nullptr) {
      server->runCursorMacro(payload);
    }
    return true;
  }

  return false;
}
