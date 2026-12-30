/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/dialogs/ClickMacroDialog.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

using namespace deskflow::cursors;

namespace {

QString clickWord(int count)
{
  const int mod10 = count % 10;
  const int mod100 = count % 100;
  if (mod10 == 1 && mod100 != 11) {
    return QStringLiteral("клик");
  }
  if (mod10 >= 2 && mod10 <= 4 && (mod100 < 12 || mod100 > 14)) {
    return QStringLiteral("клика");
  }
  return QStringLiteral("кликов");
}

QString macroListText(const Macro &macro)
{
  int clicks = 0;
  for (const auto &step : macro.steps) {
    clicks += step.clicks;
  }
  const auto name = macro.name.trimmed().isEmpty() ? QStringLiteral("Новый сценарий") : macro.name.trimmed();
  return QStringLiteral("%1\n%2 %3").arg(name).arg(clicks).arg(clickWord(clicks));
}

QString uniqueMacroName(const QList<Macro> &macros, const QString &base)
{
  for (int number = 1;; ++number) {
    auto candidate = number == 1 ? base : QStringLiteral("%1 %2").arg(base).arg(number);
    if (candidate.size() > kMaxNameLength) {
      candidate.truncate(kMaxNameLength);
    }
    const bool exists = std::any_of(macros.cbegin(), macros.cend(), [&candidate](const Macro &macro) {
      return macro.name.trimmed().compare(candidate, Qt::CaseInsensitive) == 0;
    });
    if (!exists) {
      return candidate;
    }
  }
}

QSpinBox *makeSpinBox(QWidget *parent, int minimum, int maximum, int value, const QString &suffix)
{
  auto *spin = new QSpinBox(parent);
  spin->setRange(minimum, maximum);
  spin->setValue(value);
  spin->setSuffix(suffix);
  spin->setAlignment(Qt::AlignCenter);
  spin->setMinimumWidth(72);
  return spin;
}

const ComputerMonitors *findComputer(const QList<ComputerMonitors> &layouts, const QString &name)
{
  for (const auto &computer : layouts) {
    if (computer.name == name) {
      return &computer;
    }
  }
  return nullptr;
}

QString monitorLocationWord(const MonitorInfo &monitor, const MonitorInfo *primary)
{
  if (primary == nullptr || monitor.primary) {
    return QStringLiteral("основной");
  }
  if (monitor.bounds.top() >= primary->bounds.bottom()) {
    return QStringLiteral("под основным");
  }
  if (monitor.bounds.bottom() <= primary->bounds.top()) {
    return QStringLiteral("над основным");
  }
  if (monitor.bounds.left() >= primary->bounds.right()) {
    return QStringLiteral("справа от основного");
  }
  if (monitor.bounds.right() <= primary->bounds.left()) {
    return QStringLiteral("слева от основного");
  }
  return QStringLiteral("дополнительный");
}

QString monitorDisplayName(const MonitorInfo &monitor, const QList<MonitorInfo> &monitors, int ordinal)
{
  return QStringLiteral("Монитор %1 — %2, %3×%4")
      .arg(ordinal + 1)
      .arg(monitorLocationWord(monitor, primaryMonitor(monitors)))
      .arg(monitor.bounds.width())
      .arg(monitor.bounds.height());
}

} // namespace

ClickMacroDialog::ClickMacroDialog(
    QWidget *parent, QList<Macro> macros, bool canRunNow, QList<ComputerMonitors> monitorLayouts,
    QString localComputerName
)
    : QDialog(parent),
      m_macros(std::move(macros)),
      m_canRunNow(canRunNow),
      m_monitorLayouts(std::move(monitorLayouts)),
      m_localComputerName(std::move(localComputerName))
{
  setWindowTitle(QStringLiteral("Сценарии кликов"));
  resize(1020, 640);

  auto *root = new QVBoxLayout(this);
  root->setContentsMargins(14, 12, 14, 12);
  root->setSpacing(10);

  auto *intro = new QLabel(
      QStringLiteral(
          "Сценарий — это последовательность кликов мышью на выбранном ПК. Если этот ПК сейчас не активен, "
          "курсор перейдёт на него, выполнит клики и вернётся точно туда, откуда вы его отправили. "
          "Работает при включённой быстрой смене сервера («Вручную» или «Автоматически»)."
      ),
      this
  );
  intro->setWordWrap(true);
  root->addWidget(intro);

  auto *split = new QHBoxLayout();
  split->setSpacing(14);
  root->addLayout(split, 1);

  auto *left = new QVBoxLayout();
  auto *listTitle = new QLabel(QStringLiteral("Сценарии"), this);
  auto listTitleFont = listTitle->font();
  listTitleFont.setBold(true);
  listTitle->setFont(listTitleFont);
  m_list = new QListWidget(this);
  m_list->setObjectName(QStringLiteral("clickMacroList"));
  m_list->setMinimumWidth(210);
  m_list->setMaximumWidth(275);
  m_list->setAlternatingRowColors(true);
  m_list->setToolTip(QStringLiteral("Выберите сценарий, чтобы отредактировать его справа."));
  left->addWidget(listTitle);
  left->addWidget(m_list, 1);

  auto *listButtons = new QHBoxLayout();
  auto *addButton = new QPushButton(QStringLiteral("Добавить"), this);
  auto *duplicateButton = new QPushButton(QStringLiteral("Дублировать"), this);
  auto *removeButton = new QPushButton(QStringLiteral("Удалить"), this);
  addButton->setObjectName(QStringLiteral("clickMacroAdd"));
  duplicateButton->setObjectName(QStringLiteral("clickMacroDuplicate"));
  removeButton->setObjectName(QStringLiteral("clickMacroRemove"));
  addButton->setToolTip(QStringLiteral("Создать новый сценарий с одним кликом в центре."));
  duplicateButton->setToolTip(QStringLiteral("Сделать копию выбранного сценария."));
  removeButton->setToolTip(QStringLiteral("Удалить выбранный сценарий."));
  listButtons->addWidget(addButton);
  listButtons->addWidget(duplicateButton);
  listButtons->addWidget(removeButton);
  left->addLayout(listButtons);
  split->addLayout(left);

  auto *right = new QVBoxLayout();
  m_emptyHint = new QLabel(QStringLiteral("Сценариев пока нет. Нажмите «Добавить» слева, чтобы создать первый."), this);
  m_emptyHint->setWordWrap(true);
  right->addWidget(m_emptyHint);

  m_editor = new QWidget(this);
  auto *editorLayout = new QVBoxLayout(m_editor);
  editorLayout->setContentsMargins(0, 0, 0, 0);
  editorLayout->setSpacing(8);

  auto *form = new QFormLayout();
  m_nameEdit = new QLineEdit(m_editor);
  m_nameEdit->setObjectName(QStringLiteral("clickMacroName"));
  m_nameEdit->setMaxLength(kMaxNameLength);
  m_nameEdit->setPlaceholderText(QStringLiteral("Например: «Открыть окно на втором ПК»"));
  form->addRow(QStringLiteral("Название:"), m_nameEdit);

  m_targetCombo = new QComboBox(m_editor);
  m_targetCombo->setObjectName(QStringLiteral("clickMacroTarget"));
  m_targetCombo->setToolTip(
      QStringLiteral("На каком ПК выполнять клики. Можно выбрать любой подключённый компьютер, включая этот.")
  );
  bool needsAutoTarget = m_monitorLayouts.isEmpty();
  for (const auto &macro : std::as_const(m_macros)) {
    if (macro.targetComputer.isEmpty()) {
      needsAutoTarget = true;
    }
  }
  if (needsAutoTarget) {
    m_targetCombo->addItem(QStringLiteral("Другой ПК (автоматически)"), QString());
  }
  for (const auto &computer : m_monitorLayouts) {
    auto label = computer.name;
    if (!m_localComputerName.isEmpty()) {
      label += computer.name == m_localComputerName ? QStringLiteral(" (этот ПК)") : QStringLiteral(" (другой ПК)");
    } else if (computer.local) {
      label += QStringLiteral(" (сервер)");
    }
    m_targetCombo->addItem(label, computer.name);
  }
  form->addRow(QStringLiteral("Выполнять на:"), m_targetCombo);

  m_delaySpin = new QSpinBox(m_editor);
  m_delaySpin->setObjectName(QStringLiteral("clickMacroDelay"));
  m_delaySpin->setRange(kMinDelayMs, kMaxDelayMs);
  m_delaySpin->setSingleStep(100);
  m_delaySpin->setSuffix(QStringLiteral(" мс"));
  m_delaySpin->setValue(300);
  m_delaySpin->setToolTip(QStringLiteral(
      "Сколько ждать после перехода на выбранный ПК и после каждого клика. 300 мс — хорошее значение "
      "для обычных окон; увеличьте, если окно на выбранном ПК открывается медленно."
  ));
  form->addRow(QStringLiteral("Пауза перед каждым кликом:"), m_delaySpin);
  editorLayout->addLayout(form);

  auto *stepsTitle = new QLabel(QStringLiteral("Клики по порядку"), m_editor);
  auto stepsTitleFont = stepsTitle->font();
  stepsTitleFont.setBold(true);
  stepsTitle->setFont(stepsTitleFont);
  editorLayout->addWidget(stepsTitle);

  m_steps = new QTableWidget(0, 5, m_editor);
  m_steps->setObjectName(QStringLiteral("clickMacroSteps"));
  m_steps->setHorizontalHeaderLabels(
      {QStringLiteral("Монитор"), QStringLiteral("X, %"), QStringLiteral("Y, %"), QStringLiteral("Кнопка"),
       QStringLiteral("Кликов")}
  );
  m_steps->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  m_steps->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  m_steps->verticalHeader()->setDefaultSectionSize(32);
  m_steps->setSelectionBehavior(QAbstractItemView::SelectRows);
  m_steps->setSelectionMode(QAbstractItemView::SingleSelection);
  m_steps->setEditTriggers(QAbstractItemView::NoEditTriggers);
  m_steps->setMinimumHeight(150);
  m_steps->setToolTip(
      QStringLiteral("Каждая строка — один клик. Сначала выберите монитор, затем X и Y в процентах внутри него.")
  );
  editorLayout->addWidget(m_steps, 1);

  auto *stepButtons = new QHBoxLayout();
  auto *addStepButton = new QPushButton(QStringLiteral("Добавить клик"), m_editor);
  addStepButton->setObjectName(QStringLiteral("clickMacroAddStep"));
  addStepButton->setToolTip(QStringLiteral("Добавить следующий клик. Начнёт с координат и кнопки предыдущего."));
  m_removeStepButton = new QPushButton(QStringLiteral("Удалить клик"), m_editor);
  m_upStepButton = new QPushButton(QStringLiteral("Выше"), m_editor);
  m_downStepButton = new QPushButton(QStringLiteral("Ниже"), m_editor);
  stepButtons->addWidget(addStepButton);
  stepButtons->addWidget(m_removeStepButton);
  stepButtons->addStretch(1);
  stepButtons->addWidget(m_upStepButton);
  stepButtons->addWidget(m_downStepButton);
  editorLayout->addLayout(stepButtons);

  auto *stepsHint = new QLabel(
      QStringLiteral(
          "X и Y — проценты внутри выбранного в строке монитора: 0 % — левый/верхний край, 50 % — центр, "
          "100 % — правый/нижний край. «Кликов: 2» — двойной клик в этой точке. Клики выполняются "
          "по порядку сверху вниз."
      ),
      m_editor
  );
  stepsHint->setWordWrap(true);
  editorLayout->addWidget(stepsHint);

  right->addWidget(m_editor, 1);
  split->addLayout(right, 1);

  auto *safetyHint = new QLabel(
      QStringLiteral(
          "Во время выполнения не двигайте мышью и не нажимайте кнопки: обычно сценарий занимает меньше "
          "пары секунд. Если после запуска переключить ПК, сценарий остановится."
      ),
      this
  );
  safetyHint->setWordWrap(true);
  root->addWidget(safetyHint);

  auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
  buttonBox->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
  buttonBox->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
  m_runButton = buttonBox->addButton(QStringLiteral("Выполнить сейчас"), QDialogButtonBox::ActionRole);
  m_runButton->setObjectName(QStringLiteral("clickMacroRun"));
  m_runButton->setToolTip(
      m_canRunNow ? QStringLiteral("Сохранить изменения и сразу выполнить выбранный сценарий на выбранном ПК.")
                  : QStringLiteral("Сейчас недоступно: нужны два активных ПК и включённая быстрая смена сервера.")
  );
  root->addWidget(buttonBox);

  connect(buttonBox, &QDialogButtonBox::accepted, this, &ClickMacroDialog::accept);
  connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
  connect(addButton, &QPushButton::clicked, this, &ClickMacroDialog::addMacro);
  connect(duplicateButton, &QPushButton::clicked, this, &ClickMacroDialog::duplicateMacro);
  connect(removeButton, &QPushButton::clicked, this, &ClickMacroDialog::removeMacro);
  connect(addStepButton, &QPushButton::clicked, this, &ClickMacroDialog::addStep);
  connect(m_removeStepButton, &QPushButton::clicked, this, &ClickMacroDialog::removeStep);
  connect(m_upStepButton, &QPushButton::clicked, this, [this]() { moveStep(-1); });
  connect(m_downStepButton, &QPushButton::clicked, this, [this]() { moveStep(1); });
  connect(m_runButton, &QPushButton::clicked, this, [this]() {
    if (!validateAndSync()) {
      return;
    }
    if (m_canRunNow && m_current >= 0) {
      m_runAfterSave = m_current;
      QDialog::accept();
    }
  });

  connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) {
    if (m_updating) {
      return;
    }
    syncFormToCurrent();
    m_current = row;
    loadSelectedFromMacro();
  });
  connect(m_nameEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
    if (m_updating || m_current < 0 || m_current >= m_macros.size()) {
      return;
    }
    m_macros[m_current].name = text;
    if (auto *item = m_list->item(m_current); item != nullptr) {
      item->setText(macroListText(m_macros[m_current]));
    }
  });
  connect(m_targetCombo, &QComboBox::currentIndexChanged, this, [this](int) {
    if (m_updating || m_current < 0 || m_current >= m_macros.size()) {
      return;
    }
    syncFormToCurrent();
    normalizeStepMonitors(m_macros[m_current]);
    loadSelectedFromMacro();
  });
  connect(m_steps, &QTableWidget::itemSelectionChanged, this, &ClickMacroDialog::updateEditorState);

  m_updating = true;
  rebuildList(m_macros.isEmpty() ? -1 : 0);
}

void ClickMacroDialog::rebuildList(int selectRow)
{
  m_updating = true;
  m_list->clear();
  for (const auto &macro : std::as_const(m_macros)) {
    m_list->addItem(macroListText(macro));
  }
  if (selectRow >= 0 && selectRow < m_macros.size()) {
    m_list->setCurrentRow(selectRow);
  } else {
    selectRow = -1;
  }
  m_updating = false;

  m_current = selectRow;
  loadSelectedFromMacro();
}

void ClickMacroDialog::selectMacro(int row)
{
  if (row < 0 || row >= m_macros.size()) {
    return;
  }
  if (row == m_current) {
    loadSelectedFromMacro();
    return;
  }
  m_updating = true;
  m_list->setCurrentRow(row);
  m_updating = false;
  m_current = row;
  loadSelectedFromMacro();
}

void ClickMacroDialog::loadSelectedFromMacro()
{
  m_updating = true;
  const bool hasMacro = m_current >= 0 && m_current < m_macros.size();
  if (!hasMacro) {
    m_nameEdit->clear();
    m_targetCombo->setCurrentIndex(-1);
    m_delaySpin->setValue(300);
    m_steps->setRowCount(0);
    m_updating = false;
    updateEditorState();
    return;
  }

  const auto &macro = m_macros.at(m_current);
  m_nameEdit->setText(macro.name);
  if (m_targetCombo->findData(macro.targetComputer) < 0) {
    auto label = macro.targetComputer;
    if (label.isEmpty()) {
      label = QStringLiteral("Другой ПК (автоматически)");
    } else {
      label += QStringLiteral(" (не подключён)");
    }
    m_targetCombo->addItem(label, macro.targetComputer);
  }
  m_targetCombo->setCurrentIndex(m_targetCombo->findData(macro.targetComputer));
  m_delaySpin->setValue(macro.delayMs);
  m_steps->setRowCount(0);

  for (const auto &step : macro.steps) {
    const int row = m_steps->rowCount();
    m_steps->insertRow(row);
    for (int column = 0; column < m_steps->columnCount(); ++column) {
      m_steps->setItem(row, column, new QTableWidgetItem());
    }

    auto *monitor = new QComboBox(m_steps);
    monitor->setMinimumWidth(190);
    monitor->setObjectName(QStringLiteral("clickMacroStepMonitor"));
    fillStepMonitorCombo(monitor, macro.targetComputer, step.monitorId);
    m_steps->setCellWidget(row, 0, monitor);

    auto *x = makeSpinBox(m_steps, 0, 100, step.xPercent, QStringLiteral(" %"));
    auto *y = makeSpinBox(m_steps, 0, 100, step.yPercent, QStringLiteral(" %"));
    x->setToolTip(QStringLiteral("0 % — левый край, 50 % — середина, 100 % — правый край"));
    y->setToolTip(QStringLiteral("0 % — верхний край, 50 % — середина, 100 % — нижний край"));
    m_steps->setCellWidget(row, 1, x);
    m_steps->setCellWidget(row, 2, y);

    auto *button = new QComboBox(m_steps);
    button->addItem(QStringLiteral("Левый"), static_cast<int>(MacroButton::Left));
    button->addItem(QStringLiteral("Средний"), static_cast<int>(MacroButton::Middle));
    button->addItem(QStringLiteral("Правый"), static_cast<int>(MacroButton::Right));
    button->setCurrentIndex(button->findData(static_cast<int>(step.button)));
    m_steps->setCellWidget(row, 3, button);

    auto *clicks = makeSpinBox(m_steps, 1, kMaxClicksPerStep, step.clicks, QString());
    clicks->setToolTip(QStringLiteral("Сколько раз нажать эту кнопку в точке. 2 — двойной клик."));
    m_steps->setCellWidget(row, 4, clicks);
  }

  if (m_steps->rowCount() > 0) {
    m_steps->selectRow(0);
  }
  m_updating = false;
  updateEditorState();
}

void ClickMacroDialog::updateEditorState()
{
  const bool hasMacro = m_current >= 0 && m_current < m_macros.size();
  if (m_editor != nullptr) {
    m_editor->setEnabled(hasMacro);
  }
  if (m_emptyHint != nullptr) {
    m_emptyHint->setVisible(!hasMacro);
  }
  if (m_runButton != nullptr) {
    m_runButton->setEnabled(hasMacro && m_canRunNow);
  }
  const int row = m_steps != nullptr ? m_steps->currentRow() : -1;
  if (m_removeStepButton != nullptr) {
    m_removeStepButton->setEnabled(hasMacro && row >= 0);
  }
  if (m_upStepButton != nullptr) {
    m_upStepButton->setEnabled(hasMacro && row > 0);
  }
  if (m_downStepButton != nullptr) {
    m_downStepButton->setEnabled(hasMacro && m_steps != nullptr && row >= 0 && row + 1 < m_steps->rowCount());
  }
}

void ClickMacroDialog::syncFormToCurrent()
{
  if (m_current < 0 || m_current >= m_macros.size()) {
    return;
  }
  auto &macro = m_macros[m_current];
  macro.name = m_nameEdit->text();
  macro.targetComputer = m_targetCombo->currentData().toString();
  macro.delayMs = m_delaySpin->value();
  QList<MacroStep> steps;
  steps.reserve(m_steps->rowCount());
  for (int row = 0; row < m_steps->rowCount(); ++row) {
    const auto *monitor = qobject_cast<QComboBox *>(m_steps->cellWidget(row, 0));
    const auto *x = qobject_cast<QSpinBox *>(m_steps->cellWidget(row, 1));
    const auto *y = qobject_cast<QSpinBox *>(m_steps->cellWidget(row, 2));
    const auto *button = qobject_cast<QComboBox *>(m_steps->cellWidget(row, 3));
    const auto *clicks = qobject_cast<QSpinBox *>(m_steps->cellWidget(row, 4));
    if (monitor == nullptr || x == nullptr || y == nullptr || button == nullptr || clicks == nullptr) {
      continue;
    }
    MacroStep step;
    step.monitorId = monitor->currentData().toString();
    step.xPercent = x->value();
    step.yPercent = y->value();
    step.button = static_cast<MacroButton>(button->currentData().toInt());
    step.clicks = clicks->value();
    steps.append(step);
  }
  macro.steps = steps;
  if (auto *item = m_list->item(m_current); item != nullptr) {
    item->setText(macroListText(macro));
  }
}

void ClickMacroDialog::addMacro()
{
  syncFormToCurrent();
  if (m_macros.size() >= kMaxMacroCount) {
    QMessageBox::information(
        this, QStringLiteral("Сценарии кликов"),
        QStringLiteral("Можно сохранить не более %1 сценариев.").arg(kMaxMacroCount)
    );
    return;
  }
  Macro macro;
  macro.name = uniqueMacroName(m_macros, QStringLiteral("Сценарий"));
  macro.targetComputer = defaultTargetComputer();
  macro.delayMs = 300;
  MacroStep step;
  if (const auto *computer = findComputer(m_monitorLayouts, macro.targetComputer);
      computer != nullptr && !computer->monitors.isEmpty()) {
    step.monitorId = primaryMonitor(computer->monitors)->id;
  }
  macro.steps.append(step);
  m_macros.append(macro);
  rebuildList(m_macros.size() - 1);
  m_nameEdit->setFocus();
  m_nameEdit->selectAll();
}

void ClickMacroDialog::fillStepMonitorCombo(
    QComboBox *combo, const QString &target, const QString &selectedMonitor
) const
{
  combo->clear();
  const auto *computer = findComputer(m_monitorLayouts, target);
  if (selectedMonitor.isEmpty()) {
    combo->addItem(QStringLiteral("Весь виртуальный стол (как раньше)"), QString());
  }

  if (computer != nullptr && !computer->monitors.isEmpty()) {
    const auto monitors = sortedMonitors(computer->monitors);
    for (int i = 0; i < monitors.size(); ++i) {
      combo->addItem(monitorDisplayName(monitors.at(i), monitors, i), monitors.at(i).id);
    }
    if (!selectedMonitor.isEmpty()) {
      int index = combo->findData(selectedMonitor);
      if (index < 0) {
        index = 0;
      }
      combo->setCurrentIndex(index);
    }
  } else if (!selectedMonitor.isEmpty()) {
    combo->addItem(QStringLiteral("Монитор недоступен — весь виртуальный стол"), QString());
    combo->setCurrentIndex(0);
  }
  combo->setToolTip(QStringLiteral(
      "Физический монитор выбранного ПК. Позиция X/Y считается внутри него; «весь виртуальный стол» — старый способ."
  ));
}

void ClickMacroDialog::normalizeStepMonitors(Macro &macro) const
{
  const auto *computer = findComputer(m_monitorLayouts, macro.targetComputer);
  for (auto &step : macro.steps) {
    if (step.monitorId.isEmpty()) {
      continue;
    }
    bool found = false;
    if (computer != nullptr) {
      for (const auto &monitor : computer->monitors) {
        if (monitor.id == step.monitorId) {
          found = true;
          break;
        }
      }
    }
    if (!found) {
      if (computer != nullptr && !computer->monitors.isEmpty()) {
        step.monitorId = primaryMonitor(computer->monitors)->id;
      } else {
        step.monitorId.clear();
      }
    }
  }
}

QString ClickMacroDialog::defaultTargetComputer() const
{
  if (m_monitorLayouts.isEmpty()) {
    return {};
  }
  if (!m_localComputerName.isEmpty()) {
    for (const auto &computer : m_monitorLayouts) {
      if (computer.name != m_localComputerName) {
        return computer.name;
      }
    }
  } else {
    for (const auto &computer : m_monitorLayouts) {
      if (!computer.local) {
        return computer.name;
      }
    }
  }
  return m_monitorLayouts.first().name;
}

void ClickMacroDialog::duplicateMacro()
{
  syncFormToCurrent();
  if (m_current < 0 || m_current >= m_macros.size()) {
    return;
  }
  if (m_macros.size() >= kMaxMacroCount) {
    QMessageBox::information(
        this, QStringLiteral("Сценарии кликов"),
        QStringLiteral("Можно сохранить не более %1 сценариев.").arg(kMaxMacroCount)
    );
    return;
  }
  auto copy = m_macros.at(m_current);
  const auto baseName = copy.name.trimmed().isEmpty() ? QStringLiteral("Сценарий") : copy.name.trimmed();
  copy.name = uniqueMacroName(m_macros, baseName + QStringLiteral(" (копия)"));
  m_macros.insert(m_current + 1, copy);
  rebuildList(m_current + 1);
}

void ClickMacroDialog::removeMacro()
{
  syncFormToCurrent();
  if (m_current < 0 || m_current >= m_macros.size()) {
    return;
  }
  const auto answer = QMessageBox::question(
      this, QStringLiteral("Удалить сценарий?"),
      QStringLiteral("Удалить сценарий «%1»? Это действие нельзя отменить.").arg(m_macros.at(m_current).name),
      QMessageBox::Yes | QMessageBox::No, QMessageBox::No
  );
  if (answer != QMessageBox::Yes) {
    return;
  }
  m_macros.removeAt(m_current);
  if (m_macros.isEmpty()) {
    rebuildList(-1);
    return;
  }
  rebuildList(std::min(m_current, static_cast<int>(m_macros.size()) - 1));
}

void ClickMacroDialog::addStep()
{
  syncFormToCurrent();
  if (m_current < 0 || m_current >= m_macros.size()) {
    return;
  }
  auto &steps = m_macros[m_current].steps;
  MacroStep step;
  if (!steps.isEmpty()) {
    step = steps.last();
  }
  steps.append(step);
  loadSelectedFromMacro();
  m_steps->selectRow(m_steps->rowCount() - 1);
  m_steps->scrollToBottom();
}

void ClickMacroDialog::removeStep()
{
  syncFormToCurrent();
  if (m_current < 0 || m_current >= m_macros.size()) {
    return;
  }
  const int row = m_steps->currentRow();
  if (row < 0) {
    return;
  }
  m_macros[m_current].steps.removeAt(row);
  loadSelectedFromMacro();
  if (m_steps->rowCount() > 0) {
    m_steps->selectRow(std::min(row, m_steps->rowCount() - 1));
  }
}

void ClickMacroDialog::moveStep(int direction)
{
  syncFormToCurrent();
  if (m_current < 0 || m_current >= m_macros.size()) {
    return;
  }
  auto &steps = m_macros[m_current].steps;
  const int row = m_steps->currentRow();
  const int target = row + direction;
  if (row < 0 || target < 0 || target >= steps.size()) {
    return;
  }
  std::swap(steps[row], steps[target]);
  loadSelectedFromMacro();
  m_steps->selectRow(target);
}

bool ClickMacroDialog::validateAndSync()
{
  syncFormToCurrent();
  QSet<QString> names;
  for (int i = 0; i < m_macros.size(); ++i) {
    auto &macro = m_macros[i];
    macro.name = macro.name.trimmed();
    if (macro.name.isEmpty()) {
      selectMacro(i);
      QMessageBox::warning(this, QStringLiteral("Сценарий без названия"), QStringLiteral("Укажите название сценария."));
      m_nameEdit->setFocus();
      m_nameEdit->selectAll();
      return false;
    }
    if (names.contains(macro.name.toCaseFolded())) {
      selectMacro(i);
      QMessageBox::warning(
          this, QStringLiteral("Имена сценариев совпадают"),
          QStringLiteral("Имена сценариев должны различаться. Переименуйте «%1».").arg(macro.name)
      );
      m_nameEdit->setFocus();
      m_nameEdit->selectAll();
      return false;
    }
    names.insert(macro.name.toCaseFolded());

    if (macro.steps.isEmpty()) {
      selectMacro(i);
      QMessageBox::warning(
          this, QStringLiteral("В сценарии нет кликов"),
          QStringLiteral("В сценарии «%1» нет ни одного клика. Добавьте хотя бы один.").arg(macro.name)
      );
      return false;
    }

    QString error;
    const auto normalized = macroFromJson(macroToJson(macro), &error);
    if (!normalized) {
      selectMacro(i);
      QMessageBox::warning(
          this, QStringLiteral("Не удалось сохранить сценарий"),
          QStringLiteral("Проверьте шаги сценария «%1»: %2").arg(macro.name, error)
      );
      return false;
    }
    macro = *normalized;
  }
  return true;
}

void ClickMacroDialog::accept()
{
  if (!validateAndSync()) {
    return;
  }
  QDialog::accept();
}
