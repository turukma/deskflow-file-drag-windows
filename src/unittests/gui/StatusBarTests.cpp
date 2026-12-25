/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/widgets/StatusBar.h"

#include "deskflow/FileDragTypes.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>

namespace {

QString statusJson(quint32 localCaps, const QJsonArray &peers = {})
{
  const QJsonObject root{
      {QStringLiteral("v"), 1},
      {QStringLiteral("localCaps"), static_cast<qint64>(localCaps)},
      {QStringLiteral("peers"), peers},
  };
  return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

QPushButton *transferButton(StatusBar &bar)
{
  return bar.findChild<QPushButton *>(QStringLiteral("fileTransferStatus"));
}

} // namespace

class StatusBarTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void reflectsFileTransferState();
  void clickRequestsTransferCenter();
};

void StatusBarTests::reflectsFileTransferState()
{
  using namespace deskflow::filedrag;
  StatusBar bar;
  auto *button = transferButton(bar);
  QVERIFY(button != nullptr);
  QCOMPARE(button->text(), QStringLiteral("Перетаскивание файлов: выключено"));

  const QJsonObject modernPeer{
      {QStringLiteral("name"), QStringLiteral("Modern")},
      {QStringLiteral("protocolMinor"), 9},
      {QStringLiteral("canSendToPeer"), true},
      {QStringLiteral("canReceiveFromPeer"), true},
  };
  bar.setFileTransferStatus(statusJson(kCapSource | kCapDestination | kCapJobs, QJsonArray{modernPeer}));
  QCOMPARE(button->text(), QStringLiteral("Перетаскивание файлов: включено · доступно"));
  QVERIFY(button->toolTip().contains(QStringLiteral("Modern")));

  bar.setFileTransferStatus(statusJson(kCapSource | kCapDestination));
  QCOMPARE(button->text(), QStringLiteral("Перетаскивание файлов: включено · недоступно"));

  const QJsonObject oldPeer{
      {QStringLiteral("name"), QStringLiteral("Old")},
      {QStringLiteral("protocolMinor"), 8},
      {QStringLiteral("canSendToPeer"), false},
      {QStringLiteral("canReceiveFromPeer"), false},
  };
  bar.setFileTransferStatus(statusJson(kCapSource | kCapDestination, QJsonArray{oldPeer}));
  QCOMPARE(button->text(), QStringLiteral("Перетаскивание файлов: включено · недоступно"));

  bar.setFileTransferStatus(statusJson(kCapSource));
  QCOMPARE(button->text(), QStringLiteral("Перетаскивание файлов: выключено"));

  bar.setFileTransferStatus(QString());
  QCOMPARE(button->text(), QStringLiteral("Перетаскивание файлов: выключено"));
}

void StatusBarTests::clickRequestsTransferCenter()
{
  StatusBar bar;
  auto *button = transferButton(bar);
  QVERIFY(button != nullptr);
  QSignalSpy spy(&bar, &StatusBar::requestShowFileTransferCenter);
  button->click();
  QCOMPARE(spy.count(), 1);
}

QTEST_MAIN(StatusBarTests)
#include "StatusBarTests.moc"
