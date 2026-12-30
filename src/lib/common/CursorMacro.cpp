/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/CursorMacro.h"

#include <QJsonDocument>
#include <QJsonParseError>

namespace deskflow::cursors {
namespace {

std::optional<Macro> invalid(QString *error, const QString &message)
{
  if (error != nullptr) {
    *error = message;
  }
  return std::nullopt;
}

} // namespace

QString macroButtonToString(MacroButton button)
{
  switch (button) {
  case MacroButton::Left:
    return QStringLiteral("left");
  case MacroButton::Middle:
    return QStringLiteral("middle");
  case MacroButton::Right:
    return QStringLiteral("right");
  }
  return QStringLiteral("left");
}

bool macroButtonFromString(const QString &text, MacroButton &button)
{
  const auto normalized = text.trimmed().toLower();
  if (normalized == QStringLiteral("left")) {
    button = MacroButton::Left;
  } else if (normalized == QStringLiteral("middle")) {
    button = MacroButton::Middle;
  } else if (normalized == QStringLiteral("right")) {
    button = MacroButton::Right;
  } else {
    return false;
  }
  return true;
}

QJsonObject macroToJson(const Macro &macro)
{
  QJsonArray steps;
  for (const auto &step : macro.steps) {
    steps.append(
        QJsonObject{
            {QStringLiteral("monitor"), step.monitorId},
            {QStringLiteral("x"), step.xPercent},
            {QStringLiteral("y"), step.yPercent},
            {QStringLiteral("button"), macroButtonToString(step.button)},
            {QStringLiteral("clicks"), step.clicks},
        }
    );
  }
  return QJsonObject{
      {QStringLiteral("name"), macro.name},
      {QStringLiteral("target"), macro.targetComputer},
      {QStringLiteral("delayMs"), macro.delayMs},
      {QStringLiteral("steps"), steps},
  };
}

std::optional<Macro> macroFromJson(const QJsonObject &object, QString *error)
{
  Macro macro;
  macro.name = object.value(QStringLiteral("name")).toString().trimmed();
  if (macro.name.isEmpty()) {
    return invalid(error, QStringLiteral("macro name is empty"));
  }
  if (macro.name.size() > kMaxNameLength) {
    return invalid(error, QStringLiteral("macro name is too long"));
  }
  macro.targetComputer = object.value(QStringLiteral("target")).toString().trimmed();
  if (macro.targetComputer.size() > 256) {
    return invalid(error, QStringLiteral("macro target computer name is too long"));
  }

  macro.delayMs = object.value(QStringLiteral("delayMs")).toInt(-1);
  if (macro.delayMs < kMinDelayMs || macro.delayMs > kMaxDelayMs) {
    return invalid(error, QStringLiteral("macro delay is outside the allowed range"));
  }

  const auto stepsValue = object.value(QStringLiteral("steps"));
  if (!stepsValue.isArray()) {
    return invalid(error, QStringLiteral("macro steps are missing"));
  }
  const auto stepsArray = stepsValue.toArray();
  if (stepsArray.isEmpty()) {
    return invalid(error, QStringLiteral("macro has no steps"));
  }
  if (stepsArray.size() > kMaxMacroSteps) {
    return invalid(error, QStringLiteral("macro has too many steps"));
  }

  for (const auto &stepValue : stepsArray) {
    if (!stepValue.isObject()) {
      return invalid(error, QStringLiteral("macro step is not an object"));
    }
    const auto stepObject = stepValue.toObject();
    MacroStep step;
    step.monitorId = stepObject.value(QStringLiteral("monitor")).toString();
    if (step.monitorId.size() > 256) {
      return invalid(error, QStringLiteral("macro monitor id is too long"));
    }
    step.xPercent = stepObject.value(QStringLiteral("x")).toInt(-1);
    step.yPercent = stepObject.value(QStringLiteral("y")).toInt(-1);
    if (step.xPercent < 0 || step.xPercent > 100 || step.yPercent < 0 || step.yPercent > 100) {
      return invalid(error, QStringLiteral("macro click position is outside the screen"));
    }
    if (!macroButtonFromString(stepObject.value(QStringLiteral("button")).toString(), step.button)) {
      return invalid(error, QStringLiteral("macro click button is unknown"));
    }
    step.clicks = stepObject.value(QStringLiteral("clicks")).toInt(-1);
    if (step.clicks < 1 || step.clicks > kMaxClicksPerStep) {
      return invalid(error, QStringLiteral("macro click count is outside the allowed range"));
    }
    macro.steps.append(step);
  }

  return macro;
}

QByteArray macroToPayload(const Macro &macro)
{
  auto object = macroToJson(macro);
  object.insert(QStringLiteral("version"), kMacroFormatVersion);
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

std::optional<Macro> macroFromPayload(const QByteArray &payload, QString *error)
{
  QJsonParseError parseError;
  const auto document = QJsonDocument::fromJson(payload, &parseError);
  if (parseError.error != QJsonParseError::NoError) {
    return invalid(error, QStringLiteral("invalid macro JSON: %1").arg(parseError.errorString()));
  }
  if (!document.isObject()) {
    return invalid(error, QStringLiteral("macro payload is not an object"));
  }
  const auto object = document.object();
  const int version = object.value(QStringLiteral("version")).toInt(0);
  if (version != 1 && version != kMacroFormatVersion) {
    return invalid(error, QStringLiteral("unsupported macro format"));
  }
  return macroFromJson(object, error);
}

QString macrosToSettings(const QList<Macro> &macros)
{
  QJsonArray array;
  for (const auto &macro : macros) {
    array.append(macroToJson(macro));
  }
  const auto document = QJsonDocument(
      QJsonObject{
          {QStringLiteral("version"), kMacroFormatVersion},
          {QStringLiteral("macros"), array},
      }
  );
  return QString::fromUtf8(document.toJson(QJsonDocument::Compact));
}

QList<Macro> macrosFromSettings(const QString &json)
{
  if (json.trimmed().isEmpty()) {
    return {};
  }

  QJsonParseError parseError;
  const auto document = QJsonDocument::fromJson(json.toUtf8(), &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
    qWarning("cursor macros: ignoring unreadable settings (%s)", qPrintable(parseError.errorString()));
    return {};
  }

  const auto object = document.object();
  const int version = object.value(QStringLiteral("version")).toInt(0);
  if (version != 1 && version != kMacroFormatVersion) {
    qWarning("cursor macros: ignoring unknown settings format");
    return {};
  }
  const auto macrosValue = object.value(QStringLiteral("macros"));
  if (!macrosValue.isArray()) {
    return {};
  }

  QList<Macro> result;
  for (const auto &value : macrosValue.toArray()) {
    if (!value.isObject()) {
      continue;
    }
    QString error;
    auto macro = macroFromJson(value.toObject(), &error);
    if (!macro) {
      qWarning("cursor macros: skipping a damaged macro (%s)", qPrintable(error));
      continue;
    }
    result.append(std::move(*macro));
    if (result.size() >= kMaxMacroCount) {
      break;
    }
  }
  return result;
}

} // namespace deskflow::cursors
