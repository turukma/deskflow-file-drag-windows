/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2012 - 2016, 2026 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2002 Chris Schoeneman
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "deskflow/IClient.h"

#include "base/Event.h"
#include "base/EventTypes.h"
#include "common/Enums.h"
#include "deskflow/FileDragTypes.h"
#include "deskflow/IClipboard.h"
#include "net/NetworkAddress.h"

#include <climits>
#include <string>

class Event;
class EventQueueTimer;
namespace deskflow {
class Computer;
}
class ServerProxy;
class IDataSocket;
class ISocketFactory;
namespace deskflow {
class IStream;
}
class IEventQueue;
class Thread;
class TCPSocket;

//! Deskflow client
/*!
This class implements the top-level client algorithms for deskflow.
*/
class Client : public IClient
{
public:
  class DisconnectRequest : public EventData
  {
  public:
    enum class Kind
    {
      Disconnect,
      Refuse
    };

    DisconnectRequest(Kind kind, const char *message);
    DisconnectRequest(deskflow::core::ConnectionRefusal reason, const char *message);

    Kind kind() const
    {
      return m_kind;
    }

    deskflow::core::ConnectionRefusal refusalReason() const
    {
      return m_refusalReason;
    }

    const char *message() const
    {
      return m_message.empty() ? nullptr : m_message.c_str();
    }

  private:
    Kind m_kind = Kind::Disconnect;
    deskflow::core::ConnectionRefusal m_refusalReason = deskflow::core::ConnectionRefusal::ProtocolError;
    std::string m_message;
  };

  class FailInfo
  {
  public:
    explicit FailInfo(const char *what) : m_what(what)
    {
      // do nothing
    }
    bool m_retry = false;
    QString m_what;
  };

public:
  /*!
  This client will attempt to connect to the server using \p name
  as its name and \p address as the server's address and \p factory
  to create the socket.  \p computer is    the local computer.
  */
  Client(
      IEventQueue *events, const std::string &name, const NetworkAddress &address, ISocketFactory *socketFactory,
      deskflow::Computer *computer
  );
  Client(Client const &) = delete;
  Client(Client &&) = delete;
  ~Client() override;

  Client &operator=(Client const &) = delete;
  Client &operator=(Client &&) = delete;

  //! @name manipulators
  //@{

  //! Connect to server
  /*!
  Starts an attempt to connect to the server.  This is ignored if
  the client is trying to connect or is already connected.
  */
  void connect(size_t addressIndex = 0);
  void setServerAddress(const NetworkAddress &address);

  //! Disconnect
  /*!
  Disconnects from the server with an optional error message.
  */
  void disconnect(const char *msg);

  //! Refuse connection
  /*!
  Disconnects from the server with an optional error message.
  Unlike disconnect this function doesn't try to use other ip addresses
  */
  void refuseConnection(deskflow::core::ConnectionRefusal reason, const char *msg);

  //! Notify of handshake complete
  /*!
  Notifies the client that the connection handshake has completed.
  */
  virtual void handshakeComplete();

  //@}
  //! @name accessors
  //@{

  //! Test if connected
  /*!
  Returns true if the client is successfully connected to the server.
  */
  bool isConnected() const;

  //! Test if connecting
  /*!
  Returns true if the client is currently attempting to connect to
  the server.
  */
  bool isConnecting() const;

  //! Get address of server
  /*!
  Returns the address of the server the client is connected (or wants
  to connect) to.
  */
  NetworkAddress getServerAddress() const;

  //! Return last resolved adresses count
  size_t getLastResolvedAddressesCount() const
  {
    return m_resolvedAddressesCount;
  }
  size_t getMaximumClipboardReceiveSizeBytes() const;

  //! File drag capabilities of this computer (deskflow::filedrag::Capability)
  uint32_t fileDragCapabilities() const;
  //! True when this session negotiated the optional two-way input role swap
  bool roleSwapSupported() const;

  //@}
  //! @name file drag
  //@{

  //! A file drag message from the server, called by the server proxy
  void fileDragReceive(const deskflow::filedrag::Message &message);
  //! Recompute the peer list shown by the transfer status UI after kMsgDFileDragCaps
  void fileTransferCapsChanged();

  //@}

  // IComputer overrides
  void *getEventTarget() const final;
  bool getClipboard(ClipboardID id, IClipboard *) const override;
  void getShape(int32_t &x, int32_t &y, int32_t &width, int32_t &height) const override;
  void getCursorPos(int32_t &x, int32_t &y) const override;

  // IClient overrides
  void enter(int32_t xAbs, int32_t yAbs, uint32_t seqNum, KeyModifierMask mask, bool forScreensaver) override;
  bool leave() override;
  void setClipboard(ClipboardID, const IClipboard *) override;
  void grabClipboard(ClipboardID) override;
  void setClipboardDirty(ClipboardID, bool) override;
  void keyDown(KeyID, KeyModifierMask, KeyButton, const std::string &) override;
  void keyRepeat(KeyID, KeyModifierMask, int32_t count, KeyButton, const std::string &lang) override;
  void keyUp(KeyID, KeyModifierMask, KeyButton) override;
  void mouseDown(ButtonID) override;
  void mouseUp(ButtonID) override;
  void mouseMove(int32_t xAbs, int32_t yAbs) override;
  void mouseRelativeMove(int32_t xRel, int32_t yRel) override;
  void mouseWheel(int32_t xDelta, int32_t yDelta) override;
  void screensaver(bool activate) override;
  void resetOptions() override;
  void setOptions(const OptionsList &options) override;
  std::string getName() const override;

  //! Ask the server to move the cursor to \p computer.
  void requestSwitchToComputer(const std::string &computer);
  //! Ask the server to run a click macro on the other computer.
  void runCursorMacro(const std::string &payload);
  //! Compact JSON with this computer's physical display layout (for DMON).
  QString monitorLayoutJson() const;
  //! Pass the server's monitor layout broadcast to the local GUI.
  void monitorLayoutsFromServer(const std::string &encoded);

  //! Called by the server proxy when the server says which computer has the cursor.
  void activeComputerChanged(const std::string &active, const std::string &computers) const;
  //! Called when Scroll Lock blocks cursor transitions on the server side.
  void cursorLockChanged(bool locked) const;
  void cursorLockBlocked() const;
  void cursorArrival() const;

  //! Called by the server proxy with what's needed to take over as server.
  void swapInfoReceived(uint32_t edges, const std::string &config);

  //! Called by the server proxy when the server accepted a role swap.
  void roleSwapAccepted() const;

  //! Called by the server proxy when the server asks this computer to start the request.
  void roleSwapInvited() const;

  //! Ask the server to let this computer take over as server.
  void requestRoleSwap(const std::string &hosts);

  //! The DirectionMask of this computer's edges that lead to the server.
  uint32_t swapEdges() const
  {
    return m_swapEdges;
  }

private:
  void saveRelativeRestorePosition();
  void sendClipboard(ClipboardID);
  void sendEvent(deskflow::EventTypes);
  void sendConnectionFailedEvent(const char *msg);
  void setupConnecting();
  void setupConnection();
  bool setupComputer(int16_t protocolMinor);
  void setupTimer();
  void cleanup();
  void cleanupConnecting();
  void cleanupConnection();
  void cleanupComputer();
  void cleanupTimer();
  void cleanupStream();
  void handleConnected();
  void handleConnectionFailed(const Event &event);
  void handleConnectTimeout();
  void handleOutputError();
  void handleDisconnected();
  void handleDisconnectRequested(const Event &event);
  void handleShapeChanged();
  void handleClipboardGrabbed(const Event &event);
  void handleHello();
  void handleSuspend();
  void handleResume();
  void sendClipboardThread(void *);
  void bindNetworkInterface(IDataSocket *socket) const;
  void handleFileDragEvent(const Event &event);
  void fileDragCancelLocal(deskflow::filedrag::CancelReason reason);
  void fileDragConnectionLost();
  // client to server drags
  void fileDragWatch(uint32_t sides);
  void fileDragHandOff(uint32_t dragId);
  bool fileDragReceiveOutgoing(const deskflow::filedrag::Message &message);
  void updateFileTransferPeers();

private:
  std::string m_name;
  NetworkAddress m_serverAddress;
  ISocketFactory *m_socketFactory = nullptr;
  deskflow::Computer *m_computer = nullptr;
  deskflow::IStream *m_stream = nullptr;
  EventQueueTimer *m_timer = nullptr;
  ServerProxy *m_server = nullptr;
  bool m_ready = false;
  bool m_active = false;
  uint32_t m_swapEdges = 0;
  std::string m_swapConfig;
  bool m_suspended = false;
  bool m_connectOnResume = false;
  bool m_ownClipboard[kClipboardEnd];
  bool m_sentClipboard[kClipboardEnd];
  IClipboard::Time m_timeClipboard[kClipboardEnd];
  std::string m_dataClipboard[kClipboardEnd];
  IEventQueue *m_events = nullptr;
  bool m_useSecureNetwork = false;
  bool m_enableClipboard = true;
  bool m_relativeMouseMoves = false;
  bool m_hasRelativeRestorePosition = false;
  int32_t m_relativeRestoreX = 0;
  int32_t m_relativeRestoreY = 0;
  size_t m_maximumClipboardSize = INT_MAX;
  size_t m_resolvedAddressesCount = 0;

  // file drag: the drag being received (0 = none) and whether its drag loop still runs
  // (cursor carrying the items, not dropped yet)
  uint32_t m_fileDragId = 0;
  bool m_fileDragLooping = false;
  // input that cancelled a drag is not passed on, nor is its release
  KeyButton m_fileDragSwallowKey = 0;
  ButtonID m_fileDragSwallowButton = 0;
  // client to server: sides of this screen the server asked to watch, and the drag being
  // sent from here (0 = none) while the cursor is on the server
  uint32_t m_fileDragWatchSides = 0;
  uint32_t m_fileDragOutId = 0;
  int16_t m_serverProtocolMinor = 0;
};
