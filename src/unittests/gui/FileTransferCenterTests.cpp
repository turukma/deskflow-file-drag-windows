/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/FileTransferCenter.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTest>

namespace {

QString compact(const QJsonObject &object)
{
  return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

} // namespace

class FileTransferCenterTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void statusExplainsLegacyPeer();
  void jobsExposeStateAndActions();
};

void FileTransferCenterTests::statusExplainsLegacyPeer()
{
  FileTransferCenter center;
  const QJsonObject modernPeer{
      {QStringLiteral("name"), QStringLiteral("Modern")},
      {QStringLiteral("protocolMinor"), 9},
      {QStringLiteral("caps"), 31},
      {QStringLiteral("canSendToPeer"), true},
      {QStringLiteral("canReceiveFromPeer"), true},
      {QStringLiteral("canSendFiles"), true},
      {QStringLiteral("canClipboardFiles"), true},
  };
  const QJsonObject oldPeer{
      {QStringLiteral("name"), QStringLiteral("Old")},
      {QStringLiteral("protocolMinor"), 8},
      {QStringLiteral("caps"), 0},
      {QStringLiteral("canSendToPeer"), false},
      {QStringLiteral("canReceiveFromPeer"), false},
      {QStringLiteral("canSendFiles"), false},
      {QStringLiteral("canClipboardFiles"), false},
  };
  center.setStatusJson(compact({
      {QStringLiteral("v"), 1},
      {QStringLiteral("role"), QStringLiteral("server")},
      {QStringLiteral("localCaps"), 31},
      {QStringLiteral("hasJobEngine"), true},
      {QStringLiteral("generatedAt"), QStringLiteral("2026-01-01T00:00:00Z")},
      {QStringLiteral("peers"), QJsonArray{modernPeer, oldPeer}},
  }));

  const auto *peers = center.findChild<QTableWidget *>(QStringLiteral("transferPeers"));
  QVERIFY(peers != nullptr);
  QCOMPARE(peers->rowCount(), 2);
  QCOMPARE(peers->item(0, 0)->text(), QStringLiteral("Modern"));
  QCOMPARE(peers->item(0, 1)->text(), QStringLiteral("1.9+"));
  QCOMPARE(peers->item(0, 4)->text(), QStringLiteral("Да"));
  QCOMPARE(peers->item(1, 1)->text(), QStringLiteral("1.8"));
  QVERIFY(center.hasLegacyPeer());

  const QString diagnostic = center.diagnosticText();
  QVERIFY(diagnostic.contains(QStringLiteral("Peer: Modern | protocol: 1.9")));
  QVERIFY(diagnostic.contains(QStringLiteral("jobs: Нет | clipboard files: Нет")));
  QVERIFY(diagnostic.contains(QStringLiteral("Role: server")));
}

void FileTransferCenterTests::jobsExposeStateAndActions()
{
  FileTransferCenter center;
  const QJsonObject moving{
      {QStringLiteral("id"), 3400000000.0},
      {QStringLiteral("mode"), QStringLiteral("inbox")},
      {QStringLiteral("direction"), QStringLiteral("incoming")},
      {QStringLiteral("peer"), QStringLiteral("Modern")},
      {QStringLiteral("state"), QStringLiteral("transferring")},
      {QStringLiteral("bytesDone"), 1048576},
      {QStringLiteral("bytesTotal"), 4194304},
      {QStringLiteral("canCancel"), true},
      {QStringLiteral("canOpenFolder"), false},
      {QStringLiteral("canPublish"), false},
  };
  const QJsonObject done{
      {QStringLiteral("id"), 3400000001.0},
      {QStringLiteral("mode"), QStringLiteral("clipboard")},
      {QStringLiteral("direction"), QStringLiteral("incoming")},
      {QStringLiteral("peer"), QStringLiteral("Modern")},
      {QStringLiteral("state"), QStringLiteral("completed")},
      {QStringLiteral("canCancel"), false},
      {QStringLiteral("canOpenFolder"), true},
      {QStringLiteral("canPublish"), false},
  };
  center.setJobsJson(compact({
      {QStringLiteral("v"), 1},
      {QStringLiteral("jobs"), QJsonArray{moving, done}},
  }));
  const auto *jobs = center.findChild<QTableWidget *>(QStringLiteral("transferJobs"));
  QVERIFY(jobs != nullptr);
  QCOMPARE(jobs->rowCount(), 2);
  QCOMPARE(jobs->item(0, 3)->text(), QStringLiteral("Передача"));
  QVERIFY(jobs->item(0, 4)->text().contains(QStringLiteral("25%")));
  QCOMPARE(jobs->item(1, 3)->text(), QStringLiteral("Готово"));
  const auto cancelButtons = jobs->cellWidget(0, 5)->findChildren<QPushButton *>(QStringLiteral("cancelTransferJob"));
  QCOMPARE(cancelButtons.size(), 1);
  const auto openButtons = jobs->cellWidget(1, 5)->findChildren<QPushButton *>(QStringLiteral("openTransferFolder"));
  QCOMPARE(openButtons.size(), 1);
}

QTEST_MAIN(FileTransferCenterTests)
#include "FileTransferCenterTests.moc"
