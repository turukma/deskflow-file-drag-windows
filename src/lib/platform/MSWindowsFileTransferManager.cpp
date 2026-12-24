/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/MSWindowsFileTransferManager.h"

#include "deskflow/ipc/CoreIpc.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using namespace deskflow::filedrag;

struct MSWindowsFileTransferManager::Impl
{
  Impl(bool primary_, SendMessage send_) : primary(primary_), send(std::move(send_))
  {
  }

  //! Compact UTF-8 JSON in a form that can travel through the line based core IPC.
  static QString encode(const QJsonObject &object)
  {
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
  }

  void publishStatus()
  {
    QJsonArray peerArray;
    for (const auto &peer : peers) {
      QJsonObject row;
      row.insert(QStringLiteral("name"), QString::fromStdString(peer.name));
      row.insert(QStringLiteral("protocolMinor"), peer.protocolMinor);
      row.insert(QStringLiteral("caps"), static_cast<qint64>(peer.remoteCaps));
      row.insert(QStringLiteral("canSendToPeer"), peer.canSendToPeer);
      row.insert(QStringLiteral("canReceiveFromPeer"), peer.canReceiveFromPeer);
      row.insert(QStringLiteral("canSendFiles"), jobTransferAvailable(localCaps, peer.remoteCaps));
      row.insert(QStringLiteral("canReceiveFiles"), jobTransferAvailable(localCaps, peer.remoteCaps));
      row.insert(QStringLiteral("canClipboardFiles"), fileClipboardAvailable(localCaps, peer.remoteCaps));
      peerArray.append(row);
    }

    QJsonObject root;
    root.insert(QStringLiteral("v"), 1);
    root.insert(QStringLiteral("seq"), static_cast<qint64>(++sequence));
    root.insert(QStringLiteral("role"), primary ? QStringLiteral("server") : QStringLiteral("client"));
    root.insert(QStringLiteral("localCaps"), static_cast<qint64>(localCaps));
    root.insert(QStringLiteral("hasJobEngine"), handlesJobs());
    root.insert(QStringLiteral("peers"), peerArray);
    root.insert(
        QStringLiteral("generatedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)
    );

    const auto encoded = encode(root);
    if (encoded == lastStatus) {
      return;
    }
    lastStatus = encoded;
    ipcSendToClient(QStringLiteral("filedrag-status"), encoded);
  }

  //! The original drag flags are advertised only while the helper exists; job bits are
  //! independent but both peers must have them for any DFJ* message to be sent.
  bool handlesJobs() const
  {
    return (localCaps & kCapJobs) != 0;
  }

  bool primary = true;
  SendMessage send;
  uint32_t localCaps = 0;
  std::vector<FileTransferPeerInfo> peers;
  QString lastStatus;
  uint64_t sequence = 0;
};

MSWindowsFileTransferManager::MSWindowsFileTransferManager(bool primary, SendMessage sendMessage)
    : m_impl(std::make_unique<Impl>(primary, std::move(sendMessage)))
{
  m_impl->publishStatus();
}

MSWindowsFileTransferManager::~MSWindowsFileTransferManager() = default;

void MSWindowsFileTransferManager::setLocalCapabilities(uint32_t caps)
{
  if (m_impl->localCaps == caps) {
    return;
  }
  m_impl->localCaps = caps;
  m_impl->publishStatus();
}

void MSWindowsFileTransferManager::setPeers(std::vector<FileTransferPeerInfo> peers)
{
  if (m_impl->peers == peers) {
    return;
  }
  m_impl->peers = std::move(peers);
  m_impl->publishStatus();
}

bool MSWindowsFileTransferManager::handlesJobs() const
{
  return m_impl->handlesJobs();
}
