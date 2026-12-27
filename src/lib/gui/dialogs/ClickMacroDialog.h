/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "common/CursorMacro.h"

#include <QDialog>
#include <QList>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QWidget;

//! Editor for click macros sent to the other computer by Server::runCursorMacro.
class ClickMacroDialog : public QDialog
{
  Q_OBJECT

public:
  explicit ClickMacroDialog(
      QWidget *parent = nullptr, QList<deskflow::cursors::Macro> macros = {}, bool canRunNow = false
  );

  QList<deskflow::cursors::Macro> macros() const
  {
    return m_macros;
  }

  //! Row to run after saving, or -1 when the user only pressed Save.
  int runMacroAfterSave() const
  {
    return m_runAfterSave;
  }

  void accept() override;

private:
  void addMacro();
  void duplicateMacro();
  void removeMacro();
  void rebuildList(int selectRow);
  void selectMacro(int row);
  void loadSelectedFromMacro();
  void syncFormToCurrent();
  bool validateAndSync();
  void addStep();
  void removeStep();
  void moveStep(int direction);
  void reloadSteps(int selectRow = -1);
  void updateEditorState();

  QList<deskflow::cursors::Macro> m_macros;
  int m_current = -1;
  int m_runAfterSave = -1;
  bool m_updating = false;
  bool m_canRunNow = false;

  QListWidget *m_list = nullptr;
  QWidget *m_editor = nullptr;
  QLabel *m_emptyHint = nullptr;
  QLineEdit *m_nameEdit = nullptr;
  QSpinBox *m_delaySpin = nullptr;
  QTableWidget *m_steps = nullptr;
  QPushButton *m_runButton = nullptr;
  QPushButton *m_removeStepButton = nullptr;
  QPushButton *m_upStepButton = nullptr;
  QPushButton *m_downStepButton = nullptr;
};
