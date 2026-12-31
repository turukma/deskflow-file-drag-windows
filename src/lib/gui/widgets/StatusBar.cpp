/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "StatusBar.h"
#include "common/Constants.h"
#include "common/Settings.h"
#include "deskflow/FileDragTypes.h"

#include <QEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QTimer>

StatusBar::StatusBar(QWidget *parent)
    : QStatusBar{parent},
      m_btnFingerprint{new QPushButton(this)},
      m_lblSecurityIcon{new QLabel(this)},
      m_btnFileTransfer{new QPushButton(this)},
      m_lblStatus{new QLabel(this)},
      m_btnUpdate{new QPushButton(this)},
      m_retryTimer{new QTimer(this)}
{
  static const auto btnHeight = height() - 2;
  static const auto btnSize = QSize(btnHeight, btnHeight);
  static const auto iconSize = QSize(fontMetrics().height() + 2, fontMetrics().height() + 2);

  m_btnFingerprint->setFlat(true);
  m_btnFingerprint->setIcon(QIcon::fromTheme(QStringLiteral("fingerprint")));
  m_btnFingerprint->setFixedSize(btnSize);
  m_btnFingerprint->setIconSize(iconSize);
  insertPermanentWidget(0, m_btnFingerprint);
  connect(m_btnFingerprint, &QPushButton::clicked, this, &StatusBar::requestShowMyFingerprints);

  m_lblSecurityIcon->setVisible(false);
  m_lblSecurityIcon->setFixedSize(iconSize);
  m_lblSecurityIcon->setScaledContents(true);
  insertPermanentWidget(1, m_lblSecurityIcon);

  m_btnFileTransfer->setObjectName(QStringLiteral("fileTransferStatus"));
  m_btnFileTransfer->setFlat(true);
  m_btnFileTransfer->setIcon(QIcon::fromTheme(QStringLiteral("mail-attachment")));
  m_btnFileTransfer->setIconSize(iconSize);
  m_btnFileTransfer->setCursor(Qt::PointingHandCursor);
  insertPermanentWidget(2, m_btnFileTransfer);
  connect(m_btnFileTransfer, &QPushButton::clicked, this, &StatusBar::requestShowFileTransferCenter);
  updateFileTransferButton();

  m_lblStatus->setText(tr("%1 is not running").arg(kAppName));
  insertPermanentWidget(3, m_lblStatus, 1);

  m_btnUpdate->setVisible(false);
  m_btnUpdate->setFlat(true);
  m_btnUpdate->setLayoutDirection(Qt::RightToLeft);
  m_btnUpdate->setIcon(QIcon::fromTheme(QStringLiteral("software-updates-release")));
  m_btnUpdate->setFixedHeight(btnHeight);
  m_btnUpdate->setIconSize(iconSize);
  insertPermanentWidget(4, m_btnUpdate);
  connect(m_btnUpdate, &QPushButton::clicked, this, &StatusBar::requestUpdateVersion);

  m_retryTimer->setInterval(1000);
  m_retryTimer->setSingleShot(false);
  connect(m_retryTimer, &QTimer::timeout, this, &StatusBar::updateTimerLabel);

  updateText();
  adjustSize();
}

// clang-format off
void StatusBar::setStatus(ConnectionState connectionState, ProcessState processState, bool isServer)
{
  if (m_retryTimer->isActive())
    m_retryTimer->stop();
  setSecurityIconVisible(false);
  switch (processState) {
    using enum ProcessState;
    case Starting:
      m_connectionInterval = -1;
      m_lblStatus->setText(tr("%1 is starting...").arg(kAppName));
      break;

    case RetryPending:
      m_connectionInterval = -1;
      m_lblStatus->setText(tr("%1 will retry in a moment...").arg(kAppName));
      break;

    case Stopping:
        m_connectionInterval = -1;
      m_lblStatus->setText(tr("%1 is stopping...").arg(kAppName));
      break;

    case Stopped:
      m_connectionInterval = -1;
      m_lblStatus->setText(tr("%1 is not running").arg(kAppName));
      break;

    case Started: {
      switch (connectionState) {
        using enum ConnectionState;

        case Listening: {
          if (isServer) {
            setSecurityIconVisible(true);
            m_lblStatus->setText(tr("%1 is waiting for clients").arg(kAppName));
          }
          break;
        }

        case Connecting:
          updateTimerLabel();
          if (Settings::value(Settings::Client::DynamicConnectionRetry).toBool())
            m_retryTimer->start();
          break;

        case Connected: {
          setSecurityIconVisible(true);
          m_connectionInterval = -1;
          if (!isServer) {
            m_lblStatus->setText(tr("%1 is connected as client of %2")
                                     .arg(kAppName, Settings::value(Settings::Client::RemoteHost).toString()));
          }
          break;
        }

        case Disconnected:
          m_lblStatus->setText(tr("%1 is disconnected").arg(kAppName));
          m_connectionInterval = -1;
          break;
      }
    }
  }
}
// clang-format on
void StatusBar::setServerClients(const QStringList &clients)
{
  if (clients.isEmpty()) {
    m_lblStatus->setText(tr("%1 is waiting for clients").arg(kAppName));
    m_lblStatus->setToolTip("");
    return;
  }
  const auto clientCount = static_cast<int>(clients.size());
  static const auto comma = QStringLiteral(", ");
  static const auto newLine = QStringLiteral("\n");
  //: Shown when in server mode and at least 1 client is connected
  //: %1 is replaced by the app name
  //: %2 will be a list of at least one client
  //: %n will be replaced by the number of clients (n is >=1), it is not requried to be in the translation
  const auto text = tr("%1 is connected, with %n client(s): %2", "", clientCount).arg(kAppName, clients.join(comma));
  m_lblStatus->setText(text);

  const auto toolTipString = clientCount == 1 ? "" : tr("Clients:\n %1").arg(clients.join(newLine));
  m_lblStatus->setToolTip(toolTipString);
}

void StatusBar::setSecurityIconVisible(bool visible)
{
  m_lblSecurityIcon->setVisible(visible);
}

void StatusBar::setConnectionInterval(int newInterval)
{
  m_connectionInterval = newInterval;
}

bool StatusBar::securityIconVisible() const
{
  return m_lblSecurityIcon->isVisible();
}

void StatusBar::setFileTransferStatus(const QString &json)
{
  m_fileTransferEnabled = false;
  m_fileTransferAvailable = false;
  m_fileTransferAvailablePeers.clear();

  if (!json.isEmpty()) {
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(json.toUtf8(), &error);
    if (error.error == QJsonParseError::NoError && document.isObject()) {
      const auto object = document.object();
      if (object.value(QStringLiteral("v")).toInt() == 1) {
        const auto caps = static_cast<uint32_t>(object.value(QStringLiteral("localCaps")).toInteger());
        using namespace deskflow::filedrag;
        m_fileTransferEnabled = (caps & (kCapSource | kCapDestination)) == (kCapSource | kCapDestination);
        if (m_fileTransferEnabled) {
          for (const auto &value : object.value(QStringLiteral("peers")).toArray()) {
            const auto peer = value.toObject();
            if (peer.value(QStringLiteral("canSendToPeer")).toBool() &&
                peer.value(QStringLiteral("canReceiveFromPeer")).toBool()) {
              m_fileTransferAvailable = true;
              const auto name = peer.value(QStringLiteral("name")).toString();
              if (!name.isEmpty() && !m_fileTransferAvailablePeers.contains(name)) {
                m_fileTransferAvailablePeers.append(name);
              }
            }
          }
        }
      }
    }
  }
  updateFileTransferButton();
}

void StatusBar::setBtnFingerprintVisible(bool visible)
{
  m_btnFingerprint->setVisible(visible);
}

void StatusBar::updateFound(const QString &version)
{
  m_updateVersion = version;
  m_btnUpdate->setVisible(true);
  m_btnUpdate->setText(QStringLiteral("Обновление %1").arg(version));
  m_btnUpdate->setToolTip(QStringLiteral("Доступна версия %1. Нажмите, чтобы скачать и установить.").arg(version));
}

void StatusBar::changeEvent(QEvent *e)
{
  QStatusBar::changeEvent(e);
  if (e->type() == QEvent::LanguageChange)
    updateText();
}

void StatusBar::updateText()
{
  m_btnFingerprint->setToolTip(tr("View local fingerprint"));
  m_btnUpdate->setText(
      m_updateVersion.isEmpty() ? tr("Update available") : QStringLiteral("Обновление %1").arg(m_updateVersion)
  );
  setSecurityLevel(m_securityLevel);
  updateFileTransferButton();
}

void StatusBar::updateFileTransferButton()
{
  QString text;
  QString toolTip;
  if (!m_fileTransferEnabled) {
    text = QStringLiteral("Перетаскивание файлов: выключено");
    toolTip = QStringLiteral(
        "Обычное перетаскивание файлов сейчас выключено. Нажмите, чтобы открыть окно «Передача файлов»."
    );
  } else if (m_fileTransferAvailable) {
    text = QStringLiteral("Перетаскивание файлов: включено · доступно");
    const auto peers = m_fileTransferAvailablePeers.isEmpty() ? QStringLiteral("подключённым ПК")
                                                              : m_fileTransferAvailablePeers.join(QStringLiteral(", "));
    toolTip = QStringLiteral("Перетаскивание файлов доступно с: %1. Нажмите, чтобы открыть окно «Передача файлов».")
                  .arg(peers);
  } else {
    text = QStringLiteral("Перетаскивание файлов: включено · недоступно");
    toolTip = QStringLiteral(
        "Перетаскивание файлов включено, но совместимого подключённого ПК сейчас нет. "
        "Нажмите, чтобы открыть окно «Передача файлов»."
    );
  }
  m_btnFileTransfer->setText(text);
  m_btnFileTransfer->setToolTip(toolTip);
  m_btnFileTransfer->setAccessibleName(text);
}

void StatusBar::updateTimerLabel()
{
  QString text;
  if (m_connectionInterval < 2 || !Settings::value(Settings::Client::DynamicConnectionRetry).toBool()) {
    text = tr("%1 is connecting...").arg(kAppName);
  } else {
    text = tr("%1 is waiting %2 seconds before the next retry").arg(kAppName, QString::number(m_connectionInterval));
    m_connectionInterval--;
  }
  m_lblStatus->setText(text);
}

void StatusBar::setSecurityIcon(bool encrypted)
{
  const auto icon = QIcon::fromTheme(encrypted ? QIcon::ThemeIcon::SecurityHigh : QIcon::ThemeIcon::SecurityLow);
  m_lblSecurityIcon->setPixmap(icon.pixmap(QSize(32, 32)));
  m_encrypted = encrypted;
  setSecurityLevel(m_securityLevel);
}

void StatusBar::setSecurityLevel(const QString &securityLevel)
{
  m_securityLevel = securityLevel;
  const auto txt = m_encrypted ? tr("%1 Encryption Enabled").arg(m_securityLevel) : tr("Encryption Disabled");
  m_lblSecurityIcon->setToolTip(txt);
}
