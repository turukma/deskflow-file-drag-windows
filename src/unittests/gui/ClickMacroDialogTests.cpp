/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/CursorArrivalEffect.h"
#include "gui/dialogs/ClickMacroDialog.h"
#include "gui/dialogs/SettingsDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDir>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTest>

using namespace deskflow::cursors;

namespace {

Macro sampleMacro()
{
  Macro macro;
  macro.name = QStringLiteral("Открыть окно");
  macro.targetComputer = QStringLiteral("MSI");
  macro.delayMs = 420;
  MacroStep first;
  first.monitorId = QStringLiteral("MSI-main");
  first.xPercent = 30;
  first.yPercent = 40;
  macro.steps.append(first);
  MacroStep second;
  second.monitorId = QStringLiteral("MSI-upper");
  second.xPercent = 60;
  second.yPercent = 70;
  second.button = MacroButton::Right;
  second.clicks = 2;
  macro.steps.append(second);
  return macro;
}

QList<ComputerMonitors> sampleLayouts()
{
  ComputerMonitors local;
  local.name = QStringLiteral("DESKTOP-ASUS");
  local.local = true;
  local.monitors = {
      MonitorInfo{QStringLiteral("ASUS-main"), QRect(0, 0, 1920, 1080), true},
      MonitorInfo{QStringLiteral("ASUS-upper"), QRect(0, -1080, 1920, 1080), false},
  };

  ComputerMonitors remote;
  remote.name = QStringLiteral("MSI");
  remote.monitors = {
      MonitorInfo{QStringLiteral("MSI-main"), QRect(0, 0, 2560, 1440), true},
      MonitorInfo{QStringLiteral("MSI-upper"), QRect(0, -1440, 2560, 1440), false},
  };
  return {local, remote};
}

} // namespace

class ClickMacroDialogTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void showsSavedMacro();
  void addsAndSaves();
  void newMacroUsesDefaultTargetAndPrimaryMonitor();
  void changingTargetFallsBackToPrimaryMonitor();
  void arrivalSettingsShowsRealMonitors();
  void duplicateGetsUniqueName();
  void runButtonAcceptsForImmediateRun();
  void previewDialogs();
};

void ClickMacroDialogTests::showsSavedMacro()
{
  ClickMacroDialog dialog(nullptr, {sampleMacro()}, true);
  auto *list = dialog.findChild<QListWidget *>(QStringLiteral("clickMacroList"));
  auto *name = dialog.findChild<QLineEdit *>(QStringLiteral("clickMacroName"));
  auto *delay = dialog.findChild<QSpinBox *>(QStringLiteral("clickMacroDelay"));
  auto *steps = dialog.findChild<QTableWidget *>(QStringLiteral("clickMacroSteps"));
  QVERIFY(list != nullptr);
  QVERIFY(name != nullptr);
  QVERIFY(delay != nullptr);
  QVERIFY(steps != nullptr);
  QCOMPARE(list->count(), 1);
  QCOMPARE(name->text(), QStringLiteral("Открыть окно"));
  QCOMPARE(delay->value(), 420);
  QCOMPARE(steps->rowCount(), 2);
  auto *x = qobject_cast<QSpinBox *>(steps->cellWidget(0, 1));
  QVERIFY(x != nullptr);
  QCOMPARE(x->value(), 30);
}

void ClickMacroDialogTests::addsAndSaves()
{
  ClickMacroDialog dialog;
  auto *list = dialog.findChild<QListWidget *>(QStringLiteral("clickMacroList"));
  auto *add = dialog.findChild<QPushButton *>(QStringLiteral("clickMacroAdd"));
  auto *name = dialog.findChild<QLineEdit *>(QStringLiteral("clickMacroName"));
  auto *delay = dialog.findChild<QSpinBox *>(QStringLiteral("clickMacroDelay"));
  auto *steps = dialog.findChild<QTableWidget *>(QStringLiteral("clickMacroSteps"));
  auto *addStep = dialog.findChild<QPushButton *>(QStringLiteral("clickMacroAddStep"));
  QVERIFY(list != nullptr);
  QVERIFY(add != nullptr);
  QVERIFY(name != nullptr);
  QVERIFY(delay != nullptr);
  QVERIFY(steps != nullptr);
  QVERIFY(addStep != nullptr);

  add->click();
  QCOMPARE(list->count(), 1);
  name->setText(QStringLiteral("Мой сценарий"));
  delay->setValue(500);
  auto *x = qobject_cast<QSpinBox *>(steps->cellWidget(0, 1));
  QVERIFY(x != nullptr);
  x->setValue(25);
  addStep->click();
  QCOMPARE(steps->rowCount(), 2);

  dialog.accept();
  QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
  const auto macros = dialog.macros();
  QCOMPARE(macros.size(), 1);
  QCOMPARE(macros.at(0).name, QStringLiteral("Мой сценарий"));
  QCOMPARE(macros.at(0).delayMs, 500);
  QCOMPARE(macros.at(0).steps.size(), 2);
  QCOMPARE(macros.at(0).steps.at(0).xPercent, 25);
  QCOMPARE(macros.at(0).steps.at(1).xPercent, 25);
  QVERIFY(macros.at(0).targetComputer.isEmpty());
  QVERIFY(macros.at(0).steps.at(0).monitorId.isEmpty());
}

void ClickMacroDialogTests::newMacroUsesDefaultTargetAndPrimaryMonitor()
{
  ClickMacroDialog dialog(nullptr, {}, true, sampleLayouts(), QStringLiteral("DESKTOP-ASUS"));
  auto *add = dialog.findChild<QPushButton *>(QStringLiteral("clickMacroAdd"));
  QVERIFY(add != nullptr);
  add->click();
  dialog.accept();

  const auto macros = dialog.macros();
  QCOMPARE(macros.size(), 1);
  QCOMPARE(macros.at(0).targetComputer, QStringLiteral("MSI"));
  QCOMPARE(macros.at(0).steps.size(), 1);
  QCOMPARE(macros.at(0).steps.at(0).monitorId, QStringLiteral("MSI-main"));
  QCOMPARE(macros.at(0).steps.at(0).xPercent, 50);
  QCOMPARE(macros.at(0).steps.at(0).yPercent, 50);
}

void ClickMacroDialogTests::changingTargetFallsBackToPrimaryMonitor()
{
  ClickMacroDialog dialog(nullptr, {sampleMacro()}, false, sampleLayouts(), QStringLiteral("DESKTOP-ASUS"));
  auto *target = dialog.findChild<QComboBox *>(QStringLiteral("clickMacroTarget"));
  QVERIFY(target != nullptr);
  const int localIndex = target->findData(QStringLiteral("DESKTOP-ASUS"));
  QVERIFY(localIndex >= 0);
  target->setCurrentIndex(localIndex);

  const auto macros = dialog.macros();
  QCOMPARE(macros.size(), 1);
  QCOMPARE(macros.at(0).targetComputer, QStringLiteral("DESKTOP-ASUS"));
  QCOMPARE(macros.at(0).steps.at(0).monitorId, QStringLiteral("ASUS-main"));
  QCOMPARE(macros.at(0).steps.at(1).monitorId, QStringLiteral("ASUS-main"));
}

void ClickMacroDialogTests::arrivalSettingsShowsRealMonitors()
{
  ServerConfig config;
  SettingsDialog dialog(nullptr, config, 1, sampleLayouts());
  auto *target = dialog.findChild<QComboBox *>(QStringLiteral("comboCursorArrivalTarget"));
  auto *monitor = dialog.findChild<QComboBox *>(QStringLiteral("comboCursorArrivalMonitor"));
  auto *trail = dialog.findChild<QCheckBox *>(QStringLiteral("checkCursorTrail"));
  auto *trailSeconds = dialog.findChild<QSpinBox *>(QStringLiteral("spinCursorTrailSeconds"));
  QVERIFY(target != nullptr);
  QVERIFY(monitor != nullptr);
  QVERIFY(trail != nullptr);
  QVERIFY(trailSeconds != nullptr);
  QCOMPARE(trailSeconds->minimum(), 1);
  QCOMPARE(trailSeconds->maximum(), 10);
  QCOMPARE(trailSeconds->suffix(), QStringLiteral(" сек"));
  QCOMPARE(target->currentData().toString(), QStringLiteral("MSI"));
  QVERIFY(target->currentText().contains(QStringLiteral("другой ПК")));
  QCOMPARE(monitor->count(), 2);
  QVERIFY(monitor->itemText(0).contains(QStringLiteral("основной")));
  QVERIFY(monitor->itemText(0).contains(QStringLiteral("2560×1440")));
  QVERIFY(monitor->itemText(1).contains(QStringLiteral("над основным")));

  target->setCurrentIndex(target->findData(QStringLiteral("DESKTOP-ASUS")));
  QCOMPARE(monitor->count(), 2);
  QVERIFY(monitor->itemText(0).contains(QStringLiteral("1920×1080")));
}

void ClickMacroDialogTests::duplicateGetsUniqueName()
{
  ClickMacroDialog dialog(nullptr, {sampleMacro()}, false);
  auto *duplicate = dialog.findChild<QPushButton *>(QStringLiteral("clickMacroDuplicate"));
  auto *list = dialog.findChild<QListWidget *>(QStringLiteral("clickMacroList"));
  QVERIFY(duplicate != nullptr);
  QVERIFY(list != nullptr);
  duplicate->click();
  QCOMPARE(list->count(), 2);

  dialog.accept();
  const auto macros = dialog.macros();
  QCOMPARE(macros.size(), 2);
  QVERIFY(macros.at(0).name != macros.at(1).name);
  QCOMPARE(macros.at(1).steps.size(), macros.at(0).steps.size());
}

void ClickMacroDialogTests::runButtonAcceptsForImmediateRun()
{
  ClickMacroDialog dialog(nullptr, {sampleMacro()}, true);
  auto *run = dialog.findChild<QPushButton *>(QStringLiteral("clickMacroRun"));
  QVERIFY(run != nullptr);
  QVERIFY(run->isEnabled());
  run->click();
  QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
  QCOMPARE(dialog.runMacroAfterSave(), 0);
}

void ClickMacroDialogTests::previewDialogs()
{
  const auto outputDir = qEnvironmentVariable("DESKFLOW_PREVIEW_DIR");
  if (outputDir.isEmpty()) {
    QSKIP("Set DESKFLOW_PREVIEW_DIR to render offscreen previews");
  }
  QDir().mkpath(outputDir);

  ClickMacroDialog macrosDialog(nullptr, {sampleMacro()}, true, sampleLayouts(), QStringLiteral("DESKTOP-ASUS"));
  macrosDialog.show();
  QTest::qWait(100);
  QVERIFY(macrosDialog.grab().save(outputDir + QStringLiteral("/click-macro-dialog.png")));
  macrosDialog.hide();

  ServerConfig config;
  SettingsDialog settingsDialog(nullptr, config, 1, sampleLayouts());
  auto *arrival = settingsDialog.findChild<QComboBox *>(QStringLiteral("comboCursorArrivalPlace"));
  QVERIFY(arrival != nullptr);
  arrival->setCurrentIndex(arrival->findText(QStringLiteral("Своя точка…")));
  settingsDialog.show();
  QTest::qWait(100);
  QVERIFY(settingsDialog.grab().save(outputDir + QStringLiteral("/arrival-point-settings.png")));

  QCursor::setPos(0, 300);
  CursorArrivalEffect effect;
  effect.popAtCursor();
  effect.show();
  const QList<QPoint> trailPath{
      QPoint(0, 300), QPoint(45, 285), QPoint(90, 310), QPoint(135, 275), QPoint(180, 300), QPoint(220, 280),
  };
  for (const auto &point : trailPath) {
    QCursor::setPos(point);
    QTest::qWait(28);
  }
  QTest::qWait(120);
  QVERIFY(effect.grab().save(outputDir + QStringLiteral("/cursor-trail-preview.png")));
}

QTEST_MAIN(ClickMacroDialogTests)
#include "ClickMacroDialogTests.moc"
