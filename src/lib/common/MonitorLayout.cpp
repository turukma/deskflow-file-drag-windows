/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/MonitorLayout.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>

#include <algorithm>
#include <climits>

namespace deskflow::cursors {
namespace {

constexpr int kMonitorFormatVersion = 1;

bool parseMonitor(const QJsonObject &object, MonitorInfo &monitor)
{
  monitor.id = object.value(QStringLiteral("id")).toString();
  if (monitor.id.isEmpty()) {
    return false;
  }
  const int x = object.value(QStringLiteral("x")).toInt(INT_MIN);
  const int y = object.value(QStringLiteral("y")).toInt(INT_MIN);
  const int width = object.value(QStringLiteral("w")).toInt(0);
  const int height = object.value(QStringLiteral("h")).toInt(0);
  if (width <= 0 || height <= 0 || x == INT_MIN || y == INT_MIN) {
    return false;
  }
  monitor.bounds = QRect(x, y, width, height);
  monitor.primary = object.value(QStringLiteral("primary")).toBool(false);
  return true;
}

QJsonObject monitorToJson(const MonitorInfo &monitor)
{
  return QJsonObject{
      {QStringLiteral("id"), monitor.id},
      {QStringLiteral("x"), monitor.bounds.x()},
      {QStringLiteral("y"), monitor.bounds.y()},
      {QStringLiteral("w"), monitor.bounds.width()},
      {QStringLiteral("h"), monitor.bounds.height()},
      {QStringLiteral("primary"), monitor.primary},
  };
}

} // namespace

QList<MonitorInfo> sortedMonitors(const QList<MonitorInfo> &monitors)
{
  auto result = monitors;
  std::stable_sort(result.begin(), result.end(), [](const MonitorInfo &left, const MonitorInfo &right) {
    if (left.primary != right.primary) {
      return left.primary;
    }
    if (left.bounds.top() != right.bounds.top()) {
      return left.bounds.top() < right.bounds.top();
    }
    return left.bounds.left() < right.bounds.left();
  });
  return result;
}

const MonitorInfo *primaryMonitor(const QList<MonitorInfo> &monitors)
{
  if (monitors.isEmpty()) {
    return nullptr;
  }
  for (const auto &monitor : monitors) {
    if (monitor.primary) {
      return &monitor;
    }
  }
  return &monitors.constFirst();
}

QJsonArray monitorsToJson(const QList<MonitorInfo> &monitors)
{
  QJsonArray array;
  for (const auto &monitor : monitors) {
    array.append(monitorToJson(monitor));
  }
  return array;
}

QList<MonitorInfo> monitorsFromJson(const QJsonArray &array)
{
  QList<MonitorInfo> result;
  for (const auto &value : array) {
    if (!value.isObject()) {
      continue;
    }
    MonitorInfo monitor;
    if (parseMonitor(value.toObject(), monitor)) {
      result.append(monitor);
    }
  }
  return result;
}

QJsonObject monitorLayoutToJson(const QList<MonitorInfo> &monitors)
{
  return QJsonObject{
      {QStringLiteral("version"), kMonitorFormatVersion},
      {QStringLiteral("monitors"), monitorsToJson(monitors)},
  };
}

QList<MonitorInfo> monitorLayoutFromJson(const QJsonObject &object)
{
  if (object.value(QStringLiteral("version")).toInt(0) != kMonitorFormatVersion) {
    return {};
  }
  const auto value = object.value(QStringLiteral("monitors"));
  return value.isArray() ? monitorsFromJson(value.toArray()) : QList<MonitorInfo>{};
}

QString computerMonitorsToJson(const QList<ComputerMonitors> &computers)
{
  QJsonArray array;
  for (const auto &computer : computers) {
    array.append(
        QJsonObject{
            {QStringLiteral("name"), computer.name},
            {QStringLiteral("monitors"), monitorsToJson(computer.monitors)},
            {QStringLiteral("local"), computer.local},
        }
    );
  }
  const QJsonObject root{
      {QStringLiteral("version"), kMonitorFormatVersion},
      {QStringLiteral("computers"), array},
  };
  return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

QList<ComputerMonitors> computerMonitorsFromJson(const QString &json)
{
  if (json.trimmed().isEmpty()) {
    return {};
  }

  QJsonParseError error;
  const auto document = QJsonDocument::fromJson(json.toUtf8(), &error);
  if (error.error != QJsonParseError::NoError || !document.isObject()) {
    qWarning("monitor layouts: cannot read data (%s)", qPrintable(error.errorString()));
    return {};
  }
  const auto root = document.object();
  if (root.value(QStringLiteral("version")).toInt(0) != kMonitorFormatVersion) {
    return {};
  }

  const auto computersValue = root.value(QStringLiteral("computers"));
  if (!computersValue.isArray()) {
    return {};
  }

  QList<ComputerMonitors> result;
  for (const auto &value : computersValue.toArray()) {
    if (!value.isObject()) {
      continue;
    }
    const auto object = value.toObject();
    ComputerMonitors computer;
    computer.name = object.value(QStringLiteral("name")).toString();
    if (computer.name.isEmpty()) {
      continue;
    }
    computer.local = object.value(QStringLiteral("local")).toBool(false);
    computer.monitors = sortedMonitors(monitorsFromJson(object.value(QStringLiteral("monitors")).toArray()));
    result.append(computer);
  }
  return result;
}

QJsonObject arrivalPointToJson(const ArrivalPoint &point)
{
  return QJsonObject{
      {QStringLiteral("monitor"), point.monitorId},
      {QStringLiteral("mode"), static_cast<int>(point.place)},
      {QStringLiteral("x"), point.xPercent},
      {QStringLiteral("y"), point.yPercent},
  };
}

bool arrivalPointFromJson(const QJsonValue &value, ArrivalPoint &point)
{
  if (!value.isObject()) {
    return false;
  }
  const auto object = value.toObject();
  const int mode = object.value(QStringLiteral("mode")).toInt(-1);
  if (mode < static_cast<int>(ArrivalPlace::Center) || mode > static_cast<int>(ArrivalPlace::Custom)) {
    return false;
  }
  ArrivalPoint parsed;
  parsed.monitorId = object.value(QStringLiteral("monitor")).toString();
  parsed.place = static_cast<ArrivalPlace>(mode);
  parsed.xPercent = object.value(QStringLiteral("x")).toInt(50);
  parsed.yPercent = object.value(QStringLiteral("y")).toInt(50);
  if (parsed.xPercent < 0 || parsed.xPercent > 100 || parsed.yPercent < 0 || parsed.yPercent > 100) {
    return false;
  }
  point = parsed;
  return true;
}

QString arrivalPointsToSettings(const QMap<QString, ArrivalPoint> &points)
{
  QJsonObject pointsObject;
  for (auto it = points.cbegin(); it != points.cend(); ++it) {
    if (!it.key().isEmpty()) {
      pointsObject.insert(it.key(), arrivalPointToJson(it.value()));
    }
  }
  const QJsonObject root{
      {QStringLiteral("version"), kMonitorFormatVersion},
      {QStringLiteral("points"), pointsObject},
  };
  return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

QMap<QString, ArrivalPoint> arrivalPointsFromSettings(const QString &json)
{
  QMap<QString, ArrivalPoint> result;
  if (json.trimmed().isEmpty()) {
    return result;
  }

  QJsonParseError error;
  const auto document = QJsonDocument::fromJson(json.toUtf8(), &error);
  if (error.error != QJsonParseError::NoError || !document.isObject()) {
    qWarning("arrival points: cannot read settings (%s)", qPrintable(error.errorString()));
    return result;
  }
  const auto root = document.object();
  if (root.value(QStringLiteral("version")).toInt(0) != kMonitorFormatVersion) {
    return result;
  }
  const auto pointsValue = root.value(QStringLiteral("points"));
  if (!pointsValue.isObject()) {
    return result;
  }
  const auto pointsObject = pointsValue.toObject();
  for (auto it = pointsObject.constBegin(); it != pointsObject.constEnd(); ++it) {
    ArrivalPoint point;
    if (arrivalPointFromJson(it.value(), point)) {
      result.insert(it.key(), point);
    } else {
      qWarning("arrival points: skipping damaged preference for %s", qPrintable(it.key()));
    }
  }
  return result;
}

} // namespace deskflow::cursors
