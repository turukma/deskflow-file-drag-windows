/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QRect>
#include <QString>

namespace deskflow::cursors {

//! One physical display in the target computer's virtual-screen coordinates.
struct MonitorInfo
{
  QString id;
  QRect bounds;
  bool primary = false;

  bool operator==(const MonitorInfo &) const = default;
};

//! A computer name and the displays it reported.
struct ComputerMonitors
{
  QString name;
  QList<MonitorInfo> monitors;
  bool local = false;

  bool operator==(const ComputerMonitors &) const = default;
};

//! How the cursor picks its place on the selected monitor.
enum class ArrivalPlace
{
  Center = 0,
  Last = 1,
  Custom = 2,
};

//! Arrival preference for one target computer.
struct ArrivalPoint
{
  //! MonitorInfo::id; empty means the primary monitor.
  QString monitorId;
  ArrivalPlace place = ArrivalPlace::Center;
  int xPercent = 50;
  int yPercent = 50;

  bool operator==(const ArrivalPoint &) const = default;
};

//! Sorted for display: primary first, then top-to-bottom, left-to-right.
QList<MonitorInfo> sortedMonitors(const QList<MonitorInfo> &monitors);
//! The primary monitor, or the first one if none is marked as primary.
const MonitorInfo *primaryMonitor(const QList<MonitorInfo> &monitors);

QJsonArray monitorsToJson(const QList<MonitorInfo> &monitors);
QList<MonitorInfo> monitorsFromJson(const QJsonArray &array);
//! One computer's monitor layout for the DMON announcement.
QJsonObject monitorLayoutToJson(const QList<MonitorInfo> &monitors);
QList<MonitorInfo> monitorLayoutFromJson(const QJsonObject &object);
//! All connected computers' layouts sent by the server to its GUI.
QString computerMonitorsToJson(const QList<ComputerMonitors> &computers);
QList<ComputerMonitors> computerMonitorsFromJson(const QString &json);
//! Arrival preferences per target computer, stored in Settings::InputSwitch::ArrivalPoints.
QString arrivalPointsToSettings(const QMap<QString, ArrivalPoint> &points);
QMap<QString, ArrivalPoint> arrivalPointsFromSettings(const QString &json);
QJsonObject arrivalPointToJson(const ArrivalPoint &point);
bool arrivalPointFromJson(const QJsonValue &value, ArrivalPoint &point);

} // namespace deskflow::cursors
