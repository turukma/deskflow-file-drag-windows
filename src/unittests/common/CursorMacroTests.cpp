/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/CursorMacro.h"
#include "common/Settings.h"

#include <QJsonDocument>
#include <QTest>

using namespace deskflow::cursors;

namespace {

MacroStep makeStep(const QString &monitorId, int x, int y, MacroButton button, int clicks)
{
  MacroStep step;
  step.monitorId = monitorId;
  step.xPercent = x;
  step.yPercent = y;
  step.button = button;
  step.clicks = clicks;
  return step;
}

Macro makeMacro()
{
  Macro macro;
  macro.name = QStringLiteral("Проверка кнопок");
  macro.targetComputer = QStringLiteral("MSI");
  macro.delayMs = 250;
  macro.steps = {
      makeStep(QStringLiteral("monitor-1"), 50, 50, MacroButton::Left, 1),
      makeStep(QStringLiteral("monitor-1"), 10, 90, MacroButton::Right, 2),
      makeStep(QStringLiteral("monitor-2"), 100, 0, MacroButton::Middle, 5),
  };
  return macro;
}

} // namespace

class CursorMacroTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void payloadRoundTrip();
  void settingsRoundTrip();
  void invalidFieldsAreRejected();
  void payloadNeedsObjectAndVersion();
  void legacyVersionOneIsStillAccepted();
  void settingsSkipDamagedEntries();
  void settingsDefaultsAreRegistered();
};

void CursorMacroTests::payloadRoundTrip()
{
  const auto source = makeMacro();
  const auto payload = macroToPayload(source);
  const auto encoded = payload.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
  QVERIFY(!encoded.contains('='));
  const auto decoded = QByteArray::fromBase64(encoded, QByteArray::Base64UrlEncoding);
  QCOMPARE(decoded, payload);

  const auto parsed = macroFromPayload(decoded);
  QVERIFY(parsed.has_value());
  QCOMPARE(parsed->name, source.name);
  QCOMPARE(parsed->targetComputer, source.targetComputer);
  QCOMPARE(parsed->delayMs, source.delayMs);
  QCOMPARE(parsed->steps.size(), source.steps.size());
  for (int i = 0; i < source.steps.size(); ++i) {
    QCOMPARE(parsed->steps.at(i).monitorId, source.steps.at(i).monitorId);
    QCOMPARE(parsed->steps.at(i).xPercent, source.steps.at(i).xPercent);
    QCOMPARE(parsed->steps.at(i).yPercent, source.steps.at(i).yPercent);
    QCOMPARE(static_cast<int>(parsed->steps.at(i).button), static_cast<int>(source.steps.at(i).button));
    QCOMPARE(parsed->steps.at(i).clicks, source.steps.at(i).clicks);
  }
}

void CursorMacroTests::settingsRoundTrip()
{
  auto first = makeMacro();
  Macro second;
  second.name = QStringLiteral("Один клик");
  second.delayMs = 300;
  second.steps.append(MacroStep{});

  const auto parsed = macrosFromSettings(macrosToSettings({first, second}));
  QCOMPARE(parsed.size(), 2);
  QCOMPARE(parsed.at(0).name, first.name);
  QCOMPARE(parsed.at(0).targetComputer, first.targetComputer);
  QCOMPARE(parsed.at(0).steps.size(), first.steps.size());
  QCOMPARE(parsed.at(1).name, second.name);
  QCOMPARE(parsed.at(1).steps.at(0).xPercent, 50);
  QCOMPARE(parsed.at(1).steps.at(0).yPercent, 50);
  QCOMPARE(static_cast<int>(parsed.at(1).steps.at(0).button), static_cast<int>(MacroButton::Left));
  QCOMPARE(parsed.at(1).steps.at(0).clicks, 1);
}

void CursorMacroTests::invalidFieldsAreRejected()
{
  const auto source = makeMacro();
  const auto base = macroToJson(source);

  auto noName = base;
  noName.insert(QStringLiteral("name"), QStringLiteral("   "));
  QVERIFY(!macroFromJson(noName).has_value());

  auto tooLongName = base;
  tooLongName.insert(QStringLiteral("name"), QString(kMaxNameLength + 1, QLatin1Char('x')));
  QVERIFY(!macroFromJson(tooLongName).has_value());

  auto badDelay = base;
  badDelay.insert(QStringLiteral("delayMs"), kMinDelayMs - 1);
  QVERIFY(!macroFromJson(badDelay).has_value());

  auto emptySteps = base;
  emptySteps.insert(QStringLiteral("steps"), QJsonArray{});
  QVERIFY(!macroFromJson(emptySteps).has_value());

  QJsonArray steps = base.value(QStringLiteral("steps")).toArray();
  auto badX = steps;
  auto first = badX.at(0).toObject();
  first.insert(QStringLiteral("x"), 101);
  badX.replace(0, first);
  auto badXObject = base;
  badXObject.insert(QStringLiteral("steps"), badX);
  QVERIFY(!macroFromJson(badXObject).has_value());

  auto badButton = steps;
  first = badButton.at(0).toObject();
  first.insert(QStringLiteral("button"), QStringLiteral("back"));
  badButton.replace(0, first);
  auto badButtonObject = base;
  badButtonObject.insert(QStringLiteral("steps"), badButton);
  QVERIFY(!macroFromJson(badButtonObject).has_value());

  auto badClicks = steps;
  first = badClicks.at(0).toObject();
  first.insert(QStringLiteral("clicks"), kMaxClicksPerStep + 1);
  badClicks.replace(0, first);
  auto badClicksObject = base;
  badClicksObject.insert(QStringLiteral("steps"), badClicks);
  QVERIFY(!macroFromJson(badClicksObject).has_value());
}

void CursorMacroTests::payloadNeedsObjectAndVersion()
{
  QVERIFY(!macroFromPayload(QByteArrayLiteral("[]")).has_value());
  QVERIFY(!macroFromPayload(QByteArrayLiteral("not json")).has_value());
  const auto noVersion = QJsonDocument(macroToJson(makeMacro())).toJson(QJsonDocument::Compact);
  QVERIFY(!macroFromPayload(noVersion).has_value());
}

void CursorMacroTests::legacyVersionOneIsStillAccepted()
{
  auto legacy = macroToJson(makeMacro());
  legacy.remove(QStringLiteral("target"));
  auto steps = legacy.value(QStringLiteral("steps")).toArray();
  for (int i = 0; i < steps.size(); ++i) {
    auto step = steps.at(i).toObject();
    step.remove(QStringLiteral("monitor"));
    steps.replace(i, step);
  }
  legacy.insert(QStringLiteral("steps"), steps);
  legacy.insert(QStringLiteral("version"), 1);
  const auto parsed = macroFromPayload(QJsonDocument(legacy).toJson(QJsonDocument::Compact));
  QVERIFY(parsed.has_value());
  QVERIFY(parsed->targetComputer.isEmpty());
  for (const auto &step : parsed->steps) {
    QVERIFY(step.monitorId.isEmpty());
  }
}

void CursorMacroTests::settingsSkipDamagedEntries()
{
  const auto good = macroToJson(makeMacro());
  auto bad = good;
  bad.insert(QStringLiteral("name"), QString());
  const auto json = QJsonDocument(
                        QJsonObject{
                            {QStringLiteral("version"), kMacroFormatVersion},
                            {QStringLiteral("macros"), QJsonArray{bad, good}},
                        }
  )
                        .toJson(QJsonDocument::Compact);
  const auto parsed = macrosFromSettings(QString::fromUtf8(json));
  QCOMPARE(parsed.size(), 1);
  QCOMPARE(parsed.at(0).name, makeMacro().name);

  QVERIFY(macrosFromSettings(QStringLiteral("broken")).isEmpty());
  QVERIFY(macrosFromSettings(QString()).isEmpty());
}

void CursorMacroTests::settingsDefaultsAreRegistered()
{
  for (const auto &key :
       {Settings::InputSwitch::ArrivalMode, Settings::InputSwitch::ArrivalXPercent,
        Settings::InputSwitch::ArrivalYPercent, Settings::InputSwitch::Macros, Settings::InputSwitch::ArrivalPoints,
        Settings::InputSwitch::CursorTrail, Settings::InputSwitch::CursorTrailSeconds,
        Settings::Gui::GitHubUpdateCheck}) {
    QVERIFY2(Settings::validKeys().contains(key), qPrintable(key));
    QVERIFY(Settings::defaultValue(key).isValid());
  }
  QCOMPARE(
      Settings::defaultValue(Settings::InputSwitch::ArrivalMode).toInt(),
      static_cast<int>(Settings::CursorArrivalCenter)
  );
  QCOMPARE(Settings::defaultValue(Settings::InputSwitch::ArrivalXPercent).toInt(), 50);
  QCOMPARE(Settings::defaultValue(Settings::InputSwitch::ArrivalYPercent).toInt(), 50);
  QVERIFY(Settings::defaultValue(Settings::InputSwitch::Macros).toString().isEmpty());
  QVERIFY(Settings::defaultValue(Settings::InputSwitch::ArrivalPoints).toString().isEmpty());
  QVERIFY(Settings::defaultValue(Settings::InputSwitch::CursorTrail).toBool());
  QCOMPARE(Settings::defaultValue(Settings::InputSwitch::CursorTrailSeconds).toInt(), 3);
  QVERIFY(Settings::defaultValue(Settings::Gui::GitHubUpdateCheck).toBool());
}

QTEST_MAIN(CursorMacroTests)
#include "CursorMacroTests.moc"
