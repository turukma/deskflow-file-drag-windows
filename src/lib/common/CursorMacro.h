/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>

#include <optional>

namespace deskflow::cursors {

enum class MacroButton
{
  Left,
  Middle,
  Right,
};

struct MacroStep
{
  //! MonitorInfo::id on targetComputer; empty keeps the old whole-screen percentages.
  QString monitorId;
  int xPercent = 50;
  int yPercent = 50;
  MacroButton button = MacroButton::Left;
  int clicks = 1;
};

struct Macro
{
  QString name;
  //! Target computer name. Empty keeps the old "the other connected PC" behavior.
  QString targetComputer;
  int delayMs = 300;
  QList<MacroStep> steps;
};

inline constexpr int kMacroFormatVersion = 2;
inline constexpr int kMaxMacroCount = 50;
inline constexpr int kMaxMacroSteps = 20;
inline constexpr int kMaxClicksPerStep = 5;
inline constexpr int kMinDelayMs = 100;
inline constexpr int kMaxDelayMs = 5000;
inline constexpr int kMaxNameLength = 60;

QString macroButtonToString(MacroButton button);
bool macroButtonFromString(const QString &text, MacroButton &button);

QJsonObject macroToJson(const Macro &macro);

//! One macro as sent with a run request. Includes the format version.
QByteArray macroToPayload(const Macro &macro);
std::optional<Macro> macroFromJson(const QJsonObject &object, QString *error = nullptr);
std::optional<Macro> macroFromPayload(const QByteArray &payload, QString *error = nullptr);

//! The whole list as stored in Settings::InputSwitch::Macros.
QString macrosToSettings(const QList<Macro> &macros);
QList<Macro> macrosFromSettings(const QString &json);

} // namespace deskflow::cursors
