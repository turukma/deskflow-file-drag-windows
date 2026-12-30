/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/MonitorLayout.h"

#include <QJsonDocument>
#include <QTest>

using namespace deskflow::cursors;

namespace {

QList<MonitorInfo> sampleMonitors()
{
  return {
      MonitorInfo{QStringLiteral("\\\\.\\DISPLAY7"), QRect(0, -1440, 2560, 1440), false},
      MonitorInfo{QStringLiteral("\\\\.\\DISPLAY6"), QRect(0, 0, 2560, 1440), true},
  };
}

} // namespace

class MonitorLayoutTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void sortingPutsPrimaryFirst();
  void monitorLayoutRoundTrip();
  void computerLayoutsRoundTrip();
  void arrivalPointsRoundTrip();
  void damagedArrivalPointsAreIgnored();
};

void MonitorLayoutTests::sortingPutsPrimaryFirst()
{
  const auto sorted = sortedMonitors(sampleMonitors());
  QCOMPARE(sorted.size(), 2);
  QVERIFY(sorted.at(0).primary);
  QCOMPARE(sorted.at(0).bounds, QRect(0, 0, 2560, 1440));
  QVERIFY(!sorted.at(1).primary);
  QCOMPARE(sorted.at(1).bounds, QRect(0, -1440, 2560, 1440));
  QCOMPARE(primaryMonitor(sorted)->id, QStringLiteral("\\\\.\\DISPLAY6"));
}

void MonitorLayoutTests::monitorLayoutRoundTrip()
{
  const auto source = sampleMonitors();
  const auto parsed = monitorLayoutFromJson(monitorLayoutToJson(source));
  QCOMPARE(parsed.size(), source.size());
  QVERIFY(parsed == source);

  QCOMPARE(monitorLayoutFromJson(QJsonObject{}).size(), 0);
  QCOMPARE(monitorsFromJson(QJsonArray{1, QJsonObject{}}).size(), 0);
}

void MonitorLayoutTests::computerLayoutsRoundTrip()
{
  const QList<ComputerMonitors> source{
      ComputerMonitors{QStringLiteral("DESKTOP-ASUS"), sortedMonitors(sampleMonitors()), true},
      ComputerMonitors{QStringLiteral("MSI"), {MonitorInfo{QStringLiteral("MSI-main"), QRect(0, 0, 1920, 1080), true}}},
  };
  const auto parsed = computerMonitorsFromJson(computerMonitorsToJson(source));
  QCOMPARE(parsed.size(), source.size());
  QVERIFY(parsed == source);
  QVERIFY(parsed.at(0).local);
  QVERIFY(!parsed.at(1).local);
  QVERIFY(computerMonitorsFromJson(QStringLiteral("broken")).isEmpty());
}

void MonitorLayoutTests::arrivalPointsRoundTrip()
{
  ArrivalPoint upper;
  upper.monitorId = QStringLiteral("\\\\.\\DISPLAY7");
  upper.place = ArrivalPlace::Custom;
  upper.xPercent = 70;
  upper.yPercent = 30;

  ArrivalPoint last;
  last.monitorId = QStringLiteral("MSI-main");
  last.place = ArrivalPlace::Last;
  last.xPercent = 12;
  last.yPercent = 34;

  const QMap<QString, ArrivalPoint> source{
      {QStringLiteral("DESKTOP-ASUS"), upper},
      {QStringLiteral("MSI"), last},
  };
  const auto parsed = arrivalPointsFromSettings(arrivalPointsToSettings(source));
  QCOMPARE(parsed.size(), 2);
  QVERIFY(parsed.value(QStringLiteral("DESKTOP-ASUS")) == upper);
  QVERIFY(parsed.value(QStringLiteral("MSI")) == last);
  QVERIFY(arrivalPointsFromSettings(QString()).isEmpty());
}

void MonitorLayoutTests::damagedArrivalPointsAreIgnored()
{
  QJsonObject point{
      {QStringLiteral("monitor"), QStringLiteral("monitor-1")},
      {QStringLiteral("mode"), 2},
      {QStringLiteral("x"), 101},
      {QStringLiteral("y"), 50},
  };
  const QJsonObject root{
      {QStringLiteral("version"), 1},
      {QStringLiteral("points"), QJsonObject{{QStringLiteral("bad"), point}}},
  };
  QVERIFY(arrivalPointsFromSettings(QString::fromUtf8(QJsonDocument(root).toJson())).isEmpty());

  ArrivalPoint parsed;
  QVERIFY(!arrivalPointFromJson(QJsonValue(point), parsed));
  point.insert(QStringLiteral("x"), 50);
  point.insert(QStringLiteral("mode"), 99);
  QVERIFY(!arrivalPointFromJson(QJsonValue(point), parsed));
}

QTEST_MAIN(MonitorLayoutTests)
#include "MonitorLayoutTests.moc"
