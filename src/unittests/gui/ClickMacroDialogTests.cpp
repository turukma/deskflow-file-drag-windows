/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/dialogs/ClickMacroDialog.h"
#include "gui/dialogs/SettingsDialog.h"

#include <QComboBox>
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
  macro.delayMs = 420;
  macro.steps.append(MacroStep{30, 40, MacroButton::Left, 1});
  macro.steps.append(MacroStep{60, 70, MacroButton::Right, 2});
  return macro;
}

} // namespace

class ClickMacroDialogTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void showsSavedMacro();
  void addsAndSaves();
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
  auto *x = qobject_cast<QSpinBox *>(steps->cellWidget(0, 0));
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
  auto *x = qobject_cast<QSpinBox *>(steps->cellWidget(0, 0));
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

  ClickMacroDialog macrosDialog(nullptr, {sampleMacro()}, true);
  macrosDialog.show();
  QTest::qWait(100);
  QVERIFY(macrosDialog.grab().save(outputDir + QStringLiteral("/click-macro-dialog.png")));
  macrosDialog.hide();

  ServerConfig config;
  SettingsDialog settingsDialog(nullptr, config, 1);
  auto *arrival = settingsDialog.findChild<QComboBox *>(QStringLiteral("comboCursorArrivalPlace"));
  QVERIFY(arrival != nullptr);
  arrival->setCurrentIndex(arrival->findText(QStringLiteral("Своя точка…")));
  settingsDialog.show();
  QTest::qWait(100);
  QVERIFY(settingsDialog.grab().save(outputDir + QStringLiteral("/arrival-point-settings.png")));
}

QTEST_MAIN(ClickMacroDialogTests)
#include "ClickMacroDialogTests.moc"
