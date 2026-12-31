/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2012 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2008 Volker Lanz <vl@fidra.de>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "SettingsDialog.h"
#include "common/LogLevel.h"
#include "common/PlatformInfo.h"
#include "ui_SettingsDialog.h"

#include "common/I18N.h"
#include "common/Settings.h"
#include "gui/TlsUtility.h"
#include "gui/core/NetworkMonitor.h"
#include "gui/widgets/SettingsDialogButtonBox.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPoint>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

using namespace deskflow::gui;

namespace {

QString
monitorLocationWord(const deskflow::cursors::MonitorInfo &monitor, const deskflow::cursors::MonitorInfo *primary)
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

QString monitorDisplayName(
    const deskflow::cursors::MonitorInfo &monitor, const QList<deskflow::cursors::MonitorInfo> &monitors, int ordinal
)
{
  return QStringLiteral("Монитор %1 — %2, %3×%4")
      .arg(ordinal + 1)
      .arg(monitorLocationWord(monitor, deskflow::cursors::primaryMonitor(monitors)))
      .arg(monitor.bounds.width())
      .arg(monitor.bounds.height());
}

} // namespace

SettingsDialog::SettingsDialog(
    QWidget *parent, const ServerConfig &serverConfig, int startTab,
    const QList<deskflow::cursors::ComputerMonitors> &monitorLayouts
)
    : QDialog(parent),
      m_monitorLayouts(monitorLayouts),
      ui{std::make_unique<Ui::SettingsDialog>()},
      m_serverConfig(serverConfig),
      m_buttonBox{new SettingsDialogButtonBox(this)}
{

  ui->setupUi(this);
  layout()->addWidget(m_buttonBox);
  ui->tabWidget->setCurrentIndex(0);

  auto *inputSwitchTab = new QWidget(this);
  auto *inputSwitchLayout = new QVBoxLayout(inputSwitchTab);
  auto *inputSwitchTitle = new QLabel(QStringLiteral("Быстрая смена сервера"), inputSwitchTab);
  auto inputSwitchFont = inputSwitchTitle->font();
  inputSwitchFont.setBold(true);
  inputSwitchTitle->setFont(inputSwitchFont);
  m_inputSwitchMode = new QComboBox(inputSwitchTab);
  m_inputSwitchMode->setObjectName(QStringLiteral("comboInputSwitchMode"));
  m_inputSwitchMode->addItem(
      QStringLiteral("Выкл. — обычный Deskflow (управляет только сервер)"), Settings::InputSwitchOff
  );
  m_inputSwitchMode->addItem(
      QStringLiteral("Вручную — кнопка в главном окне / трее и горячие клавиши"), Settings::InputSwitchManual
  );
  m_inputSwitchMode->addItem(
      QStringLiteral("Автоматически — по движению местной мыши на клиенте"), Settings::InputSwitchAuto
  );
  auto *inputSwitchHint = new QLabel(
      QStringLiteral(
          "В ручном режиме в главном окне и трее доступны кнопки «Забрать управление сюда» и "
          "«Отдать управление»; на клиенте также работают Ctrl+Alt+Win+M и Ctrl+Alt+Win+стрелка "
          "в сторону второго ПК. В автоматическом режиме добавляется переключение по движению "
          "физической мыши. "
          "Нужны одинаково обновлённые ПК, режим Desktop и ровно два компьютера."
      ),
      inputSwitchTab
  );
  inputSwitchHint->setWordWrap(true);
  inputSwitchLayout->addWidget(inputSwitchTitle);
  inputSwitchLayout->addWidget(m_inputSwitchMode);
  inputSwitchLayout->addWidget(inputSwitchHint);

  inputSwitchLayout->addSpacing(12);
  auto *arrivalTitle = new QLabel(QStringLiteral("Точка прибытия курсора"), inputSwitchTab);
  auto arrivalTitleFont = arrivalTitle->font();
  arrivalTitleFont.setBold(true);
  arrivalTitle->setFont(arrivalTitleFont);
  auto *arrivalHint = new QLabel(
      QStringLiteral(
          "Куда поставить курсор на другом ПК при команде «Перевести курсор на …» — по кнопке, из трея "
          "или по горячей клавише. Выберите целевой ПК, его монитор и место на мониторе. Обычный переход "
          "мышью через край экрана настройка не меняет."
      ),
      inputSwitchTab
  );
  arrivalHint->setWordWrap(true);

  m_arrivalUnavailable = new QLabel(
      QStringLiteral(
          "Список мониторов появится, когда этот ПК работает сервером и второй ПК подключён на обновлённой "
          "сборке. Настройка хранится на сервере."
      ),
      inputSwitchTab
  );
  m_arrivalUnavailable->setWordWrap(true);

  m_arrivalControls = new QWidget(inputSwitchTab);
  auto *arrivalControlsLayout = new QVBoxLayout(m_arrivalControls);
  arrivalControlsLayout->setContentsMargins(0, 0, 0, 0);
  auto *arrivalForm = new QFormLayout();
  m_arrivalTarget = new QComboBox(m_arrivalControls);
  m_arrivalTarget->setObjectName(QStringLiteral("comboCursorArrivalTarget"));
  m_arrivalTarget->setToolTip(
      QStringLiteral("На какой компьютер переводится курсор. Для каждого ПК запоминается своя точка прибытия.")
  );
  arrivalForm->addRow(QStringLiteral("Переводим на:"), m_arrivalTarget);
  m_arrivalMonitor = new QComboBox(m_arrivalControls);
  m_arrivalMonitor->setObjectName(QStringLiteral("comboCursorArrivalMonitor"));
  m_arrivalMonitor->setToolTip(QStringLiteral("Физический монитор целевого ПК. Список приходит с самого целевого ПК."));
  arrivalForm->addRow(QStringLiteral("Монитор:"), m_arrivalMonitor);
  m_arrivalPlace = new QComboBox(m_arrivalControls);
  m_arrivalPlace->setObjectName(QStringLiteral("comboCursorArrivalPlace"));
  auto addArrivalPreset = [this](const QString &label, int xPercent, int yPercent) {
    m_arrivalPlace->addItem(label, QPoint(xPercent, yPercent));
  };
  addArrivalPreset(QStringLiteral("Центр монитора"), 50, 50);
  addArrivalPreset(QStringLiteral("Верхний левый угол"), 5, 5);
  addArrivalPreset(QStringLiteral("Верхний край, середина"), 50, 5);
  addArrivalPreset(QStringLiteral("Верхний правый угол"), 95, 5);
  addArrivalPreset(QStringLiteral("Левая сторона, середина"), 5, 50);
  addArrivalPreset(QStringLiteral("Правая сторона, середина"), 95, 50);
  addArrivalPreset(QStringLiteral("Нижний левый угол"), 5, 95);
  addArrivalPreset(QStringLiteral("Нижний край, середина"), 50, 95);
  addArrivalPreset(QStringLiteral("Нижний правый угол"), 95, 95);
  addArrivalPreset(QStringLiteral("Своя точка…"), -1, -1);
  m_arrivalPlace->addItem(QStringLiteral("Последнее место на этом ПК"));
  arrivalForm->addRow(QStringLiteral("Место на мониторе:"), m_arrivalPlace);
  arrivalControlsLayout->addLayout(arrivalForm);

  m_arrivalCustomRow = new QWidget(m_arrivalControls);
  auto *arrivalCustomLayout = new QHBoxLayout(m_arrivalCustomRow);
  arrivalCustomLayout->setContentsMargins(0, 0, 0, 0);
  arrivalCustomLayout->addWidget(new QLabel(QStringLiteral("X — слева направо:"), m_arrivalCustomRow));
  m_arrivalX = new QSpinBox(m_arrivalCustomRow);
  m_arrivalX->setObjectName(QStringLiteral("spinCursorArrivalX"));
  m_arrivalX->setRange(0, 100);
  m_arrivalX->setSuffix(QStringLiteral(" %"));
  m_arrivalX->setMinimumWidth(76);
  m_arrivalX->setToolTip(QStringLiteral("0 % — левый край, 50 % — середина, 100 % — правый край"));
  arrivalCustomLayout->addWidget(m_arrivalX);
  arrivalCustomLayout->addWidget(new QLabel(QStringLiteral("Y — сверху вниз:"), m_arrivalCustomRow));
  m_arrivalY = new QSpinBox(m_arrivalCustomRow);
  m_arrivalY->setObjectName(QStringLiteral("spinCursorArrivalY"));
  m_arrivalY->setRange(0, 100);
  m_arrivalY->setSuffix(QStringLiteral(" %"));
  m_arrivalY->setMinimumWidth(76);
  m_arrivalY->setToolTip(QStringLiteral("0 % — верхний край, 50 % — середина, 100 % — нижний край"));
  arrivalCustomLayout->addWidget(m_arrivalY);
  arrivalCustomLayout->addStretch(1);
  arrivalControlsLayout->addWidget(m_arrivalCustomRow);

  auto *arrivalFootHint = new QLabel(
      QStringLiteral(
          "X и Y — проценты внутри выбранного монитора: 0 % — левый/верхний край, 50 % — центр, "
          "100 % — правый/нижний край. Настройка действует на этом ПК, когда он работает сервером."
      ),
      inputSwitchTab
  );
  arrivalFootHint->setWordWrap(true);

  inputSwitchLayout->addWidget(arrivalTitle);
  inputSwitchLayout->addWidget(arrivalHint);
  inputSwitchLayout->addWidget(m_arrivalUnavailable);
  inputSwitchLayout->addWidget(m_arrivalControls);
  inputSwitchLayout->addWidget(arrivalFootHint);
  inputSwitchLayout->addSpacing(10);
  m_cursorTrailCheck = new QCheckBox(QStringLiteral("Шлейф за курсором после перехода"), inputSwitchTab);
  m_cursorTrailCheck->setObjectName(QStringLiteral("checkCursorTrail"));
  m_cursorTrailCheck->setToolTip(QStringLiteral(
      "Показывает цветной шлейф, который следует за курсором после прибытия на другой ПК. "
      "Настройка действует на том ПК, куда прибыл курсор."
  ));
  inputSwitchLayout->addWidget(m_cursorTrailCheck);
  auto *cursorTrailDurationRow = new QHBoxLayout();
  cursorTrailDurationRow->setContentsMargins(24, 0, 0, 0);
  cursorTrailDurationRow->addWidget(new QLabel(QStringLiteral("Длительность шлейфа:"), inputSwitchTab));
  m_cursorTrailSeconds = new QSpinBox(inputSwitchTab);
  m_cursorTrailSeconds->setObjectName(QStringLiteral("spinCursorTrailSeconds"));
  m_cursorTrailSeconds->setRange(1, 10);
  m_cursorTrailSeconds->setSuffix(QStringLiteral(" сек"));
  m_cursorTrailSeconds->setValue(3);
  m_cursorTrailSeconds->setToolTip(
      QStringLiteral("Сколько секунд после перехода шлейф следует за курсором. По умолчанию 3 секунды.")
  );
  cursorTrailDurationRow->addWidget(m_cursorTrailSeconds);
  cursorTrailDurationRow->addStretch(1);
  inputSwitchLayout->addLayout(cursorTrailDurationRow);
  auto *cursorTrailHint = new QLabel(
      QStringLiteral(
          "Шлейф рисуется на том ПК, куда прибыл курсор. Здесь его можно включить отдельно для этого компьютера; "
          "длительность — от 1 до 10 секунд."
      ),
      inputSwitchTab
  );
  cursorTrailHint->setWordWrap(true);
  inputSwitchLayout->addWidget(cursorTrailHint);
  inputSwitchLayout->addStretch(1);
  ui->tabWidget->insertTab(1, inputSwitchTab, QStringLiteral("Смена сервера"));

  // these are enabled by the control next to them
  ui->lineCommandEnter->setEnabled(false);
  ui->lineCommandExit->setEnabled(false);

  // set up the language combo
  I18N::reDetectLanguages();
  ui->comboLanguage->addItems(I18N::detectedLanguages());
  ui->comboLanguage->setCurrentText(I18N::toNativeName(I18N::currentLanguage()));

  updateText();

  ui->btnClearAllSettings->setIcon(QIcon::fromTheme(QStringLiteral("edit-clear-all")));

  ui->comboTlsKeyLength->setItemIcon(0, QIcon::fromTheme(QStringLiteral("security-medium")));
  ui->comboTlsKeyLength->setItemIcon(1, QIcon::fromTheme(QIcon::ThemeIcon::SecurityHigh));
  ui->lblTlsCertInfo->setFixedSize(28, 28);

  ui->rbIconMono->setIcon(QIcon::fromTheme(QStringLiteral("%1-symbolic").arg(kRevFqdnName)));
  ui->rbIconColorful->setIcon(QIcon::fromTheme(kRevFqdnName));

  // force the first tab, since qt creator sets the active tab as the last one
  // the developer was looking at, and it's easy to accidentally save that.
  ui->tabWidget->setCurrentIndex(0);

  // Populate the list of IP addresses
  const auto validAddresses = NetworkMonitor::validAddresses();
  for (const auto &address : validAddresses) {
    QString ipString = address;
    if (ui->comboInterface->findText(ipString) == -1) {
      ui->comboInterface->addItem(ipString, ipString);
    }
  }

  if (const auto interface = Settings::value(Settings::Core::Interface).toString();
      !interface.isEmpty() && (ui->comboInterface->findData(interface) == -1)) {
    ui->comboInterface->addItem(interface, interface);
  }

  loadFromConfig();
  logLevelChanged();
  if (startTab > 0 && startTab < ui->tabWidget->count()) {
    ui->tabWidget->setCurrentIndex(startTab);
  }

  adjustSize();
  QApplication::processEvents();
  // Word-wrapped hints settle their height only after the first layout pass.
  // Re-apply the size hint so new lower controls (the cursor-trail switch) never
  // squeeze the explanatory text on a smaller dialog width.
  adjustSize();
  QApplication::processEvents();
  setFixedHeight(height());
  // Wrapped labels can receive their final width only after the dialog is shown.
  // Re-check the height then, so the extra lower section never clips explanatory text.
  QTimer::singleShot(0, this, [this] {
    if (layout() == nullptr) {
      return;
    }
    const int needed =
        layout()->hasHeightForWidth() ? layout()->heightForWidth(width()) : layout()->sizeHint().height();
    if (needed > height()) {
      setFixedHeight(needed);
    }
  });
  setWindowFlags((windowFlags() | Qt::CustomizeWindowHint) & ~Qt::WindowMinMaxButtonsHint);

  setButtonBoxEnabledButtons();
  initConnections();
}

void SettingsDialog::changeEvent(QEvent *e)
{
  QDialog::changeEvent(e);
  if (e->type() == QEvent::LanguageChange) {
    ui->retranslateUi(this);
    updateText();
  }
}

void SettingsDialog::initConnections()
{
  connect(m_buttonBox, &SettingsDialogButtonBox::accepted, this, &SettingsDialog::accept);
  connect(m_buttonBox, &SettingsDialogButtonBox::rejected, this, &QDialog::reject);
  connect(m_buttonBox, &SettingsDialogButtonBox::reset, this, &SettingsDialog::loadFromConfig);
  connect(m_buttonBox, &SettingsDialogButtonBox::restoreDefault, this, &SettingsDialog::resetToDefault);

  connect(ui->cbRunEnterCommand, &QCheckBox::toggled, ui->lineCommandEnter, &QLineEdit::setEnabled);
  connect(ui->cbRunExitCommand, &QCheckBox::toggled, ui->lineCommandExit, &QLineEdit::setEnabled);

  connect(ui->groupSecurity, &QGroupBox::toggled, this, &SettingsDialog::updateTlsControlsEnabled);
  connect(ui->groupService, &QGroupBox::toggled, this, &SettingsDialog::updateControls);
  connect(ui->btnClearAllSettings, &QPushButton::clicked, this, &SettingsDialog::resetAllSettings);
  connect(ui->btnTlsRegenCert, &QPushButton::clicked, this, &SettingsDialog::regenCertificates);
  connect(ui->comboTlsKeyLength, &QComboBox::currentIndexChanged, this, &SettingsDialog::updateRequestedKeySize);
  connect(ui->btnTlsCertPath, &QPushButton::clicked, this, &SettingsDialog::browseCertificatePath);
  connect(ui->btnBrowseLog, &QPushButton::clicked, this, &SettingsDialog::browseLogPath);
  connect(ui->groupLogToFile, &QGroupBox::toggled, this, &SettingsDialog::setLogToFile);
  connect(ui->comboLogLevel, &QComboBox::currentIndexChanged, this, &SettingsDialog::logLevelChanged);
  connect(ui->comboLanguage, &QComboBox::currentTextChanged, this, [](const QString &lang) {
    const auto shortName = I18N::nativeTo639Name(lang);
    I18N::setLanguage(shortName);
  });

  // Connect modifiable controls
  connect(ui->rbIconMono, &QRadioButton::toggled, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->sbPort, &QSpinBox::valueChanged, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->comboLogLevel, &QComboBox::currentIndexChanged, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->comboInterface, &QComboBox::currentIndexChanged, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->comboTlsKeyLength, &QComboBox::currentIndexChanged, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->comboLanguage, &QComboBox::currentIndexChanged, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(m_inputSwitchMode, &QComboBox::currentIndexChanged, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(m_cursorTrailCheck, &QCheckBox::toggled, this, [this](bool checked) {
    m_cursorTrailSeconds->setEnabled(checked && m_cursorTrailCheck->isEnabled());
    setButtonBoxEnabledButtons();
  });
  connect(m_cursorTrailSeconds, &QSpinBox::valueChanged, this, [this](int) { setButtonBoxEnabledButtons(); });
  connect(m_arrivalTarget, &QComboBox::currentIndexChanged, this, [this](int) {
    if (m_updatingArrival) {
      return;
    }
    storeArrivalPoint();
    m_arrivalTargetName = m_arrivalTarget->currentData().toString();
    m_updatingArrival = true;
    showArrivalTarget(m_arrivalTargetName);
    m_updatingArrival = false;
    setButtonBoxEnabledButtons();
  });
  connect(m_arrivalMonitor, &QComboBox::currentIndexChanged, this, [this](int) {
    if (!m_updatingArrival) {
      setButtonBoxEnabledButtons();
    }
  });
  connect(m_arrivalPlace, &QComboBox::currentIndexChanged, this, [this](int) {
    if (m_updatingArrival) {
      return;
    }
    updateArrivalControls();
    setButtonBoxEnabledButtons();
  });
  connect(m_arrivalX, &QSpinBox::valueChanged, this, [this](int) {
    if (!m_updatingArrival) {
      setButtonBoxEnabledButtons();
    }
  });
  connect(m_arrivalY, &QSpinBox::valueChanged, this, [this](int) {
    if (!m_updatingArrival) {
      setButtonBoxEnabledButtons();
    }
  });
  connect(ui->rbAutoHide, &QRadioButton::toggled, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->cbPreventSleep, &QCheckBox::toggled, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->rbCloseToTray, &QRadioButton::toggled, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->cbElevateDaemon, &QCheckBox::toggled, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->cbAutoUpdate, &QCheckBox::toggled, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->cbGuiDebug, &QCheckBox::toggled, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->cbShowVersion, &QCheckBox::toggled, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->cbRequireClientCert, &QCheckBox::toggled, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->groupLogToFile, &QGroupBox::toggled, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->groupService, &QGroupBox::toggled, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->groupSecurity, &QGroupBox::toggled, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->lineLogFilename, &QLineEdit::textChanged, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->lineTlsCertPath, &QLineEdit::textChanged, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->cbRunEnterCommand, &QCheckBox::toggled, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->cbRunExitCommand, &QCheckBox::toggled, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->lineCommandEnter, &QLineEdit::textChanged, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(ui->lineCommandExit, &QLineEdit::textChanged, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(Settings::instance(), &Settings::settingsWritableChanged, this, &SettingsDialog::updateControls);
}

void SettingsDialog::regenCertificates()
{
  if (TlsUtility::generateCertificate()) {
    QMessageBox::information(this, tr("TLS Certificate Regenerated"), tr("TLS certificate regenerated successfully."));
    const auto certificate = Settings::value(Settings::Security::Certificate).toString();
    updateKeyLengthOnFile(certificate);
  }
}

void SettingsDialog::browseCertificatePath()
{
  QString fileName = QFileDialog::getSaveFileName(
      this, tr("Select a TLS certificate to use..."), ui->lineTlsCertPath->text(), "Cert (*.pem)", nullptr,
      QFileDialog::DontConfirmOverwrite
  );

  if (!fileName.isEmpty()) {
    ui->lineTlsCertPath->setText(fileName);

    if (QFile(fileName).exists()) {
      updateKeyLengthOnFile(fileName);
    } else {
      qDebug("no tls certificate file at: %s", qUtf8Printable(fileName));
    }
  }
}

void SettingsDialog::browseLogPath()
{
  QString fileName =
      QFileDialog::getSaveFileName(this, tr("Save log file to..."), ui->lineLogFilename->text(), "Logs (*.log *.txt)");

  if (!fileName.isEmpty()) {
    ui->lineLogFilename->setText(fileName);
  }
}

void SettingsDialog::setLogToFile(bool logToFile)
{
  ui->widgetLogFilename->setEnabled(logToFile);
}

void SettingsDialog::resetAllSettings()
{
  auto result = QMessageBox::question(
      this, tr("%1 Clear Settings").arg(kAppName),
      tr("<p>Are you sure you want to clear all settings and restart %1?</p> <p>This action cannot be undone.</p>")
          .arg(kAppName)
  );
  if (result == QMessageBox::Yes)
    Q_EMIT requestRemoveAllSettings();
}

void SettingsDialog::updateText()
{
  const auto logLevels = LogLevel::logLevelNames().count();
  const QStringList toolTips = {tr("Required messages"),        tr("Non-fatal errors"), tr("General warnings"),
                                tr("General events [Default]"), tr("Debug entries"),    tr("Verbose debug output")};
  if (ui->comboLogLevel->count() == 0) {
    const auto logLevelOptions = LogLevel::logLevelOptions();
    for (int i = 0; i < logLevels; i++) {
      ui->comboLogLevel->addItem(LogLevel::toString(i));
      ui->comboLogLevel->setItemData(i, logLevelOptions.at(i), Qt::UserRole);
      ui->comboLogLevel->setItemData(i, toolTips.at(i), Qt::ToolTipRole);
    }
  } else {
    for (int i = 0; i < logLevels; i++) {
      ui->comboLogLevel->setItemData(i, LogLevel::toString(i), Qt::DisplayRole);
      ui->comboLogLevel->setItemData(i, toolTips.at(i), Qt::ToolTipRole);
    }
  }
}

void SettingsDialog::accept()
{
  Settings::setValue(Settings::Core::Port, ui->sbPort->value());
  Settings::setValue(Settings::Core::Interface, ui->comboInterface->currentData());
  Settings::setValue(Settings::Log::Level, ui->comboLogLevel->currentData());
  Settings::setValue(Settings::Log::ToFile, ui->groupLogToFile->isChecked());
  Settings::setValue(Settings::Log::File, ui->lineLogFilename->text());
  Settings::setValue(Settings::Daemon::Elevate, ui->cbElevateDaemon->isChecked());
  Settings::setValue(Settings::Gui::Autohide, ui->rbAutoHide->isChecked());
  Settings::setValue(Settings::Gui::GitHubUpdateCheck, ui->cbAutoUpdate->isChecked());
  Settings::setValue(Settings::Core::PreventSleep, ui->cbPreventSleep->isChecked());
  Settings::setValue(Settings::Security::Certificate, ui->lineTlsCertPath->text());
  Settings::setValue(Settings::Security::KeySize, ui->comboTlsKeyLength->currentText().toInt());
  Settings::setValue(Settings::Security::TlsEnabled, ui->groupSecurity->isChecked());
  Settings::setValue(Settings::Gui::CloseToTray, ui->rbCloseToTray->isChecked());
  Settings::setValue(Settings::Gui::SymbolicTrayIcon, ui->rbIconMono->isChecked());
  Settings::setValue(Settings::Security::CheckPeers, ui->cbRequireClientCert->isChecked());
  Settings::setValue(Settings::Core::Language, I18N::nativeTo639Name(ui->comboLanguage->currentText()));
  Settings::setValue(Settings::Log::GuiDebug, ui->cbGuiDebug->isChecked());
  Settings::setValue(Settings::Gui::ShowVersionInTitle, ui->cbShowVersion->isChecked());
  Settings::setValue(Settings::Core::EnableEnterCommand, ui->cbRunEnterCommand->isChecked());
  Settings::setValue(Settings::Core::EnableExitCommand, ui->cbRunExitCommand->isChecked());
  Settings::setValue(Settings::Core::ComputerEnterCommand, ui->lineCommandEnter->text());
  Settings::setValue(Settings::Core::ComputerExitCommand, ui->lineCommandExit->text());
  Settings::setValue(Settings::InputSwitch::Mode, m_inputSwitchMode->currentData().toInt());
  Settings::setValue(Settings::InputSwitch::CursorTrail, m_cursorTrailCheck->isChecked());
  Settings::setValue(Settings::InputSwitch::CursorTrailSeconds, m_cursorTrailSeconds->value());
  storeArrivalPoint();
  Settings::setValue(Settings::InputSwitch::ArrivalPoints, arrivalPointsToSettings(m_arrivalPoints));

  Settings::ProcessMode mode;
  if (ui->groupService->isChecked())
    mode = Settings::ProcessMode::Service;
  else
    mode = Settings::ProcessMode::Desktop;
  Settings::setValue(Settings::Core::ProcessMode, mode);

  QDialog::accept();
}

void SettingsDialog::loadFromConfig()
{
  ui->sbPort->setValue(Settings::value(Settings::Core::Port).toInt());
  ui->comboLogLevel->setCurrentIndex(
      ui->comboLogLevel->findData(Settings::logLevelText(), Qt::UserRole, Qt::MatchFixedString)
  );
  ui->groupLogToFile->setChecked(Settings::value(Settings::Log::ToFile).toBool());
  ui->lineLogFilename->setText(Settings::value(Settings::Log::File).toString());
  ui->cbPreventSleep->setChecked(Settings::value(Settings::Core::PreventSleep).toBool());
  ui->cbElevateDaemon->setChecked(Settings::value(Settings::Daemon::Elevate).toBool());
  ui->cbAutoUpdate->setChecked(Settings::value(Settings::Gui::GitHubUpdateCheck).toBool());
  ui->cbGuiDebug->setChecked(Settings::value(Settings::Log::GuiDebug).toBool());
  ui->cbShowVersion->setChecked(Settings::value(Settings::Gui::ShowVersionInTitle).toBool());
  ui->cbRunEnterCommand->setChecked(Settings::value(Settings::Core::EnableEnterCommand).toBool());
  ui->cbRunExitCommand->setChecked(Settings::value(Settings::Core::EnableExitCommand).toBool());
  ui->lineCommandEnter->setText(Settings::value(Settings::Core::ComputerEnterCommand).toString());
  ui->lineCommandExit->setText(Settings::value(Settings::Core::ComputerExitCommand).toString());
  m_inputSwitchMode->setCurrentIndex(m_inputSwitchMode->findData(static_cast<int>(Settings::inputSwitchMode())));
  m_cursorTrailCheck->setChecked(Settings::value(Settings::InputSwitch::CursorTrail).toBool());
  m_cursorTrailSeconds->setValue(Settings::value(Settings::InputSwitch::CursorTrailSeconds).toInt());
  loadArrivalTargets();

  const auto processMode = Settings::value(Settings::Core::ProcessMode).value<Settings::ProcessMode>();
  ui->groupService->setChecked(processMode == Settings::ProcessMode::Service);

  if (!deskflow::platform::isWindows())
    ui->groupService->setVisible(false);

  if (Settings::value(Settings::Gui::SymbolicTrayIcon).toBool())
    ui->rbIconMono->setChecked(true);
  else
    ui->rbIconColorful->setChecked(true);

  const auto autoHide = Settings::value(Settings::Gui::Autohide).toBool();
  ui->rbAutoHide->setChecked(autoHide);
  ui->rbShowOnStart->setChecked(!autoHide);

  const auto closeToTray = Settings::value(Settings::Gui::CloseToTray).toBool();
  ui->rbCloseToTray->setChecked(closeToTray);
  ui->rbExitOnClose->setChecked(!closeToTray);

  ui->lblDebugWarning->setVisible(
      Settings::value(Settings::Log::Level).toInt() > static_cast<int>(LogLevel::Level::Info)
  );

  ui->comboInterface->setCurrentText(Settings::value(Settings::Core::Interface).toString());
  if (ui->comboInterface->currentIndex() <= 0) {
    ui->comboInterface->setCurrentIndex(0);
    m_interfaceSetOnLoad = false;
  } else {
    m_interfaceSetOnLoad = true;
  }

  qDebug() << "load from config done";

  updateControls();
}

void SettingsDialog::updateArrivalControls() const
{
  if (m_arrivalPlace == nullptr || m_arrivalCustomRow == nullptr) {
    return;
  }
  const QVariant data = m_arrivalPlace->currentData();
  const QPoint point = data.toPoint();
  const bool custom = data.isValid() && point.x() < 0;
  if (data.isValid() && !custom) {
    m_arrivalX->setValue(point.x());
    m_arrivalY->setValue(point.y());
  }
  m_arrivalCustomRow->setEnabled(custom && m_arrivalPlace->isEnabled());
}

deskflow::cursors::ArrivalPoint SettingsDialog::arrivalPointFromUi() const
{
  deskflow::cursors::ArrivalPoint point;
  point.monitorId = m_arrivalMonitor->currentData().toString();
  const QVariant data = m_arrivalPlace->currentData();
  if (!data.isValid()) {
    point.place = deskflow::cursors::ArrivalPlace::Last;
  } else if (data.toPoint() == QPoint(50, 50)) {
    point.place = deskflow::cursors::ArrivalPlace::Center;
  } else {
    point.place = deskflow::cursors::ArrivalPlace::Custom;
  }
  point.xPercent = m_arrivalX->value();
  point.yPercent = m_arrivalY->value();
  return point;
}

void SettingsDialog::storeArrivalPoint()
{
  if (m_arrivalTargetName.isEmpty() || m_arrivalPoints.isEmpty()) {
    return;
  }
  m_arrivalPoints.insert(m_arrivalTargetName, arrivalPointFromUi());
}

void SettingsDialog::loadArrivalPoint(const deskflow::cursors::ArrivalPoint &point)
{
  using namespace deskflow::cursors;

  int monitorIndex = m_arrivalMonitor->findData(point.monitorId);
  if (monitorIndex < 0 && m_arrivalMonitor->count() > 0) {
    monitorIndex = 0;
  }
  m_arrivalMonitor->setCurrentIndex(monitorIndex);

  const int xPercent = qBound(0, point.xPercent, 100);
  const int yPercent = qBound(0, point.yPercent, 100);
  m_arrivalX->setValue(xPercent);
  m_arrivalY->setValue(yPercent);

  if (point.place == ArrivalPlace::Last) {
    m_arrivalPlace->setCurrentIndex(m_arrivalPlace->count() - 1);
  } else if (point.place == ArrivalPlace::Center) {
    m_arrivalPlace->setCurrentIndex(m_arrivalPlace->findData(QPoint(50, 50)));
  } else {
    int index = m_arrivalPlace->findData(QPoint(xPercent, yPercent));
    // 50/50 has a dedicated center item; a custom center stays "custom".
    if (index < 0 || (xPercent == 50 && yPercent == 50)) {
      index = m_arrivalPlace->findData(QPoint(-1, -1));
    }
    m_arrivalPlace->setCurrentIndex(index);
  }
  updateArrivalControls();
}

void SettingsDialog::showArrivalTarget(const QString &name)
{
  using namespace deskflow::cursors;

  const ComputerMonitors *computer = nullptr;
  for (const auto &entry : m_monitorLayouts) {
    if (entry.name == name) {
      computer = &entry;
      break;
    }
  }

  m_arrivalMonitor->clear();
  if (computer != nullptr) {
    const auto monitors = sortedMonitors(computer->monitors);
    for (int i = 0; i < monitors.size(); ++i) {
      m_arrivalMonitor->addItem(monitorDisplayName(monitors.at(i), monitors, i), monitors.at(i).id);
    }
  }
  loadArrivalPoint(m_arrivalPoints.value(name, ArrivalPoint{}));
}

void SettingsDialog::loadArrivalTargets()
{
  using namespace deskflow::cursors;

  m_updatingArrival = true;
  m_arrivalPoints = arrivalPointsFromSettings(Settings::value(Settings::InputSwitch::ArrivalPoints).toString());
  m_arrivalDefaults.clear();
  m_arrivalTarget->clear();

  for (const auto &computer : m_monitorLayouts) {
    ArrivalPoint defaultPoint;
    if (const auto *primary = primaryMonitor(computer.monitors); primary != nullptr) {
      defaultPoint.monitorId = primary->id;
    }
    m_arrivalDefaults.insert(computer.name, defaultPoint);

    auto point = m_arrivalPoints.value(computer.name, defaultPoint);
    if (point.monitorId.isEmpty() ||
        std::none_of(computer.monitors.cbegin(), computer.monitors.cend(), [&point](const MonitorInfo &monitor) {
          return monitor.id == point.monitorId;
        })) {
      point.monitorId = defaultPoint.monitorId;
    }
    m_arrivalPoints.insert(computer.name, point);

    auto label = computer.name;
    label += computer.local ? QStringLiteral(" (этот ПК)") : QStringLiteral(" (другой ПК)");
    m_arrivalTarget->addItem(label, computer.name);
  }
  m_arrivalPointsOriginal = m_arrivalPoints;

  const bool hasTargets = !m_monitorLayouts.isEmpty();
  m_arrivalControls->setVisible(hasTargets);
  m_arrivalUnavailable->setVisible(!hasTargets);
  if (hasTargets) {
    int selection = 0;
    for (int i = 0; i < m_monitorLayouts.size(); ++i) {
      if (!m_monitorLayouts.at(i).local) {
        selection = i;
        break;
      }
    }
    m_arrivalTarget->setCurrentIndex(selection);
    m_arrivalTargetName = m_arrivalTarget->currentData().toString();
    showArrivalTarget(m_arrivalTargetName);
  } else {
    m_arrivalTargetName.clear();
    m_arrivalMonitor->clear();
    m_arrivalPlace->setCurrentIndex(m_arrivalPlace->findData(QPoint(50, 50)));
    m_arrivalX->setValue(50);
    m_arrivalY->setValue(50);
  }
  m_updatingArrival = false;
  updateArrivalControls();
}

void SettingsDialog::updateTlsControls()
{
  const auto certificate = Settings::value(Settings::Security::Certificate).toString();
  if (QFile(certificate).exists()) {
    updateKeyLengthOnFile(certificate);
  }

  ui->comboTlsKeyLength->setCurrentText(Settings::value(Settings::Security::KeySize).toString());

  ui->lineTlsCertPath->setText(certificate);
  ui->cbRequireClientCert->setChecked(Settings::value(Settings::Security::CheckPeers).toBool());
  ui->groupSecurity->setChecked(TlsUtility::isEnabled());

  ui->groupSecurity->setEnabled(Settings::isWritable());

  updateTlsControlsEnabled();
}

void SettingsDialog::updateTlsControlsEnabled()
{
  const auto writable = Settings::isWritable();
  const auto tlsChecked = ui->groupSecurity->isChecked();

  auto enabled = writable && tlsChecked;
  ui->lblTlsKeyLength->setEnabled(enabled);
  ui->comboTlsKeyLength->setEnabled(enabled);
  ui->lblTlsCert->setEnabled(enabled);
  ui->widgetTlsCert->setEnabled(enabled);
  ui->btnTlsRegenCert->setEnabled(enabled);
  ui->cbRequireClientCert->setEnabled(enabled && !isClientMode());
}

bool SettingsDialog::isClientMode() const
{
  return Settings::value(Settings::Core::CoreMode) == Settings::CoreMode::Client;
}

void SettingsDialog::updateKeyLengthOnFile(const QString &path)
{
  if (!QFile(path).exists()) {
    qCritical("tls certificate file not found: %s", qUtf8Printable(path));
    return;
  }

  auto length = TlsUtility::getCertKeyLength(path);
  auto labelIcon = QPixmap(QIcon::fromTheme(QIcon::ThemeIcon::SecurityLow).pixmap(24, 24));
  if (length == 2048)
    labelIcon = QPixmap(QIcon::fromTheme(QStringLiteral("security-medium")).pixmap(24, 24));
  if (length == 4096)
    labelIcon = QPixmap(QIcon::fromTheme(QIcon::ThemeIcon::SecurityHigh).pixmap(24, 24));

  ui->lblTlsCertInfo->setPixmap(labelIcon);
  ui->lblTlsCertInfo->setToolTip(QStringLiteral("Key length: %1 bits").arg(QString::number(length)));
}

void SettingsDialog::updateControls()
{
  const bool writable = Settings::isWritable();
  const bool serviceChecked = ui->groupService->isChecked();
  const bool logToFile = ui->groupLogToFile->isChecked();

  ui->sbPort->setEnabled(writable);
  ui->comboInterface->setEnabled(writable);
  ui->comboLogLevel->setEnabled(writable);
  ui->groupLogToFile->setEnabled(writable);
  ui->comboLanguage->setEnabled(writable);
  ui->cbShowVersion->setEnabled(writable);
  ui->cbGuiDebug->setEnabled(writable);
  ui->rbIconColorful->setEnabled(writable);
  ui->rbIconMono->setEnabled(writable);
  ui->rbAutoHide->setEnabled(writable);
  ui->rbShowOnStart->setEnabled(writable);
  ui->btnClearAllSettings->setEnabled(writable);
  ui->cbAutoUpdate->setEnabled(writable);
  ui->cbPreventSleep->setEnabled(writable);
  ui->lineTlsCertPath->setEnabled(writable);
  ui->comboTlsKeyLength->setEnabled(writable);
  ui->rbCloseToTray->setEnabled(writable);
  ui->rbExitOnClose->setEnabled(writable);
  ui->cbRunEnterCommand->setEnabled(writable);
  ui->cbRunExitCommand->setEnabled(writable);
  ui->lineCommandEnter->setEnabled(writable && ui->cbRunEnterCommand->isChecked());
  ui->lineCommandExit->setEnabled(writable && ui->cbRunExitCommand->isChecked());
  m_inputSwitchMode->setEnabled(writable && !serviceChecked && deskflow::platform::isWindows());
  const bool arrivalEnabled = writable && !serviceChecked && deskflow::platform::isWindows();
  m_arrivalControls->setEnabled(arrivalEnabled);
  m_cursorTrailCheck->setEnabled(arrivalEnabled);
  m_cursorTrailSeconds->setEnabled(arrivalEnabled && m_cursorTrailCheck->isChecked());

  // Portable mode only ever applies to Windows.
  // Daemon options should only be available on Windows when *not* in portable mode.
  if (!Settings::isPortableMode()) {
    ui->groupService->setEnabled(writable);
    ui->cbElevateDaemon->setEnabled(writable && serviceChecked);
  } else if (ui->groupService->isVisibleTo(ui->tabAdvanced)) {
    ui->groupService->setVisible(false);
  }

  ui->widgetLogFilename->setEnabled(writable && logToFile);

  updateTlsControls();
  updateArrivalControls();
}

void SettingsDialog::updateRequestedKeySize() const
{
  if (ui->comboTlsKeyLength->currentText() == Settings::value(Settings::Security::KeySize).toString())
    return;
  Settings::setValue(Settings::Security::KeySize, ui->comboTlsKeyLength->currentText());
}

void SettingsDialog::logLevelChanged()
{
  ui->lblDebugWarning->setVisible(ui->comboLogLevel->currentIndex() > static_cast<int>(LogLevel::Level::Info));
}

bool SettingsDialog::isModified() const
{
  const auto processMode = Settings::value(Settings::Core::ProcessMode).value<Settings::ProcessMode>();
  const bool ignoreInterface = !m_interfaceSetOnLoad && (ui->comboInterface->currentIndex() == 0);

  bool modified =
      (ui->sbPort->value() != Settings::value(Settings::Core::Port).toInt()) ||
      (ui->comboLogLevel->currentData() != Settings::logLevelText()) ||
      (ui->groupLogToFile->isChecked() != Settings::value(Settings::Log::ToFile).toBool()) ||
      (ui->lineLogFilename->text() != Settings::value(Settings::Log::File).toString()) ||
      (ui->rbAutoHide->isChecked() != Settings::value(Settings::Gui::Autohide).toBool()) ||
      (ui->cbPreventSleep->isChecked() != Settings::value(Settings::Core::PreventSleep).toBool()) ||
      (ui->rbCloseToTray->isChecked() != Settings::value(Settings::Gui::CloseToTray).toBool()) ||
      (ui->cbElevateDaemon->isChecked() != Settings::value(Settings::Daemon::Elevate).toBool()) ||
      (ui->cbAutoUpdate->isChecked() != Settings::value(Settings::Gui::GitHubUpdateCheck).toBool()) ||
      (ui->cbGuiDebug->isChecked() != Settings::value(Settings::Log::GuiDebug).toBool()) ||
      (ui->cbShowVersion->isChecked() != Settings::value(Settings::Gui::ShowVersionInTitle).toBool()) ||
      (ui->rbIconMono->isChecked() != Settings::value(Settings::Gui::SymbolicTrayIcon).toBool()) ||
      (ui->groupService->isChecked() != (processMode == Settings::ProcessMode::Service)) ||
      (ui->lineTlsCertPath->text() != Settings::value(Settings::Security::Certificate).toString()) ||
      (ui->comboTlsKeyLength->currentText() != Settings::value(Settings::Security::KeySize).toString()) ||
      (ui->groupSecurity->isChecked() != Settings::value(Settings::Security::TlsEnabled).toBool()) ||
      (ui->cbRequireClientCert->isChecked() != Settings::value(Settings::Security::CheckPeers).toBool()) ||
      (ui->cbRunEnterCommand->isChecked() != Settings::value(Settings::Core::EnableEnterCommand).toBool()) ||
      (ui->cbRunExitCommand->isChecked() != Settings::value(Settings::Core::EnableExitCommand).toBool()) ||
      (ui->lineCommandEnter->text() != Settings::value(Settings::Core::ComputerEnterCommand).toString()) ||
      (ui->lineCommandExit->text() != Settings::value(Settings::Core::ComputerExitCommand).toString()) ||
      (I18N::nativeTo639Name(ui->comboLanguage->currentText()) != Settings::value(Settings::Core::Language).toString());

  if (!ignoreInterface)
    modified = modified || ui->comboInterface->currentText() != Settings::value(Settings::Core::Interface).toString();
  modified = modified || (m_inputSwitchMode->currentData().toInt() != static_cast<int>(Settings::inputSwitchMode()));
  modified =
      modified || (m_cursorTrailCheck->isChecked() != Settings::value(Settings::InputSwitch::CursorTrail).toBool());
  modified =
      modified || (m_cursorTrailSeconds->value() != Settings::value(Settings::InputSwitch::CursorTrailSeconds).toInt());
  if (!m_arrivalTargetName.isEmpty()) {
    auto points = m_arrivalPoints;
    points.insert(m_arrivalTargetName, arrivalPointFromUi());
    modified = modified || points != m_arrivalPointsOriginal;
  }
  return modified;
}

bool SettingsDialog::isDefault() const
{
  const auto processMode = Settings::defaultValue(Settings::Core::ProcessMode).value<Settings::ProcessMode>();
  const auto logLevelIndex =
      static_cast<int>(LogLevel::fromOption(Settings::defaultValue(Settings::Log::Level).toString()));
  bool arrivalIsDefault = true;
  if (!m_arrivalDefaults.isEmpty()) {
    auto points = m_arrivalPoints;
    if (!m_arrivalTargetName.isEmpty()) {
      points.insert(m_arrivalTargetName, arrivalPointFromUi());
    }
    arrivalIsDefault = points == m_arrivalDefaults;
  }

  return (
      (ui->sbPort->value() == Settings::defaultValue(Settings::Core::Port).toInt()) &&
      (ui->comboLogLevel->currentIndex() == logLevelIndex) &&
      (ui->groupLogToFile->isChecked() == Settings::defaultValue(Settings::Log::ToFile).toBool()) &&
      (ui->lineLogFilename->text() == Settings::defaultValue(Settings::Log::File).toString()) &&
      (ui->rbAutoHide->isChecked() == Settings::defaultValue(Settings::Gui::Autohide).toBool()) &&
      (ui->cbPreventSleep->isChecked() == Settings::defaultValue(Settings::Core::PreventSleep).toBool()) &&
      (ui->rbCloseToTray->isChecked() == Settings::defaultValue(Settings::Gui::CloseToTray).toBool()) &&
      (ui->cbElevateDaemon->isChecked() == Settings::defaultValue(Settings::Daemon::Elevate).toBool()) &&
      (ui->cbAutoUpdate->isChecked() == Settings::defaultValue(Settings::Gui::GitHubUpdateCheck).toBool()) &&
      (ui->cbGuiDebug->isChecked() == Settings::defaultValue(Settings::Log::GuiDebug).toBool()) &&
      (ui->cbShowVersion->isChecked() == Settings::defaultValue(Settings::Gui::ShowVersionInTitle).toBool()) &&
      (ui->rbIconMono->isChecked() == Settings::defaultValue(Settings::Gui::SymbolicTrayIcon).toBool()) &&
      (ui->groupService->isChecked() == (processMode == Settings::ProcessMode::Service)) &&
      (ui->comboInterface->currentIndex() == 0) &&
      (ui->lineTlsCertPath->text() == Settings::defaultValue(Settings::Security::Certificate).toString()) &&
      (ui->comboTlsKeyLength->currentText() == Settings::defaultValue(Settings::Security::KeySize).toString()) &&
      (ui->groupSecurity->isChecked() == Settings::defaultValue(Settings::Security::TlsEnabled).toBool()) &&
      (ui->cbRequireClientCert->isChecked() == Settings::defaultValue(Settings::Security::CheckPeers).toBool()) &&
      (ui->lineCommandEnter->text() == Settings::defaultValue(Settings::Core::ComputerEnterCommand).toString()) &&
      (ui->lineCommandExit->text() == Settings::defaultValue(Settings::Core::ComputerExitCommand).toString()) &&
      (ui->cbRunEnterCommand->isChecked() == Settings::defaultValue(Settings::Core::EnableEnterCommand).toBool()) &&
      (ui->cbRunExitCommand->isChecked() == Settings::defaultValue(Settings::Core::EnableExitCommand).toBool()) &&
      (ui->comboLanguage->currentText() == "English") &&
      (m_inputSwitchMode->currentData().toInt() == static_cast<int>(Settings::InputSwitchOff)) &&
      (m_cursorTrailCheck->isChecked() == Settings::defaultValue(Settings::InputSwitch::CursorTrail).toBool()) &&
      (m_cursorTrailSeconds->value() == Settings::defaultValue(Settings::InputSwitch::CursorTrailSeconds).toInt()) &&
      arrivalIsDefault
  );
}

void SettingsDialog::resetToDefault()
{
  ui->sbPort->setValue(Settings::defaultValue(Settings::Core::Port).toInt());
  ui->comboLogLevel->setCurrentIndex(
      static_cast<int>(LogLevel::fromOption(Settings::defaultValue(Settings::Log::Level).toString()))
  );
  ui->groupLogToFile->setChecked(Settings::defaultValue(Settings::Log::ToFile).toBool());
  ui->lineLogFilename->setText(Settings::defaultValue(Settings::Log::File).toString());
  ui->cbPreventSleep->setChecked(Settings::defaultValue(Settings::Core::PreventSleep).toBool());
  ui->cbElevateDaemon->setChecked(Settings::defaultValue(Settings::Daemon::Elevate).toBool());
  ui->cbAutoUpdate->setChecked(Settings::defaultValue(Settings::Gui::GitHubUpdateCheck).toBool());
  ui->cbGuiDebug->setChecked(Settings::defaultValue(Settings::Log::GuiDebug).toBool());
  ui->cbShowVersion->setChecked(Settings::defaultValue(Settings::Gui::ShowVersionInTitle).toBool());
  ui->cbRunEnterCommand->setChecked(Settings::defaultValue(Settings::Core::EnableEnterCommand).toBool());
  ui->cbRunExitCommand->setChecked(Settings::defaultValue(Settings::Core::EnableExitCommand).toBool());
  ui->lineCommandEnter->setText(Settings::defaultValue(Settings::Core::ComputerEnterCommand).toString());
  ui->lineCommandExit->setText(Settings::defaultValue(Settings::Core::ComputerExitCommand).toString());

  const auto autoHide = Settings::defaultValue(Settings::Gui::Autohide).toBool();
  ui->rbCloseToTray->setChecked(autoHide);
  ui->rbExitOnClose->setChecked(!autoHide);

  const auto closeToTray = Settings::defaultValue(Settings::Gui::CloseToTray).toBool();
  ui->rbCloseToTray->setChecked(closeToTray);
  ui->rbExitOnClose->setChecked(!closeToTray);

  const auto processMode = Settings::defaultValue(Settings::Core::ProcessMode).value<Settings::ProcessMode>();
  ui->groupService->setChecked(processMode == Settings::ProcessMode::Service);

  if (!deskflow::platform::isWindows())
    ui->groupService->setVisible(false);

  if (Settings::defaultValue(Settings::Gui::SymbolicTrayIcon).toBool())
    ui->rbIconMono->setChecked(true);
  else
    ui->rbIconColorful->setChecked(true);

  ui->lblDebugWarning->setVisible(false);

  ui->comboInterface->setCurrentIndex(0);
  m_inputSwitchMode->setCurrentIndex(m_inputSwitchMode->findData(static_cast<int>(Settings::InputSwitchOff)));
  m_cursorTrailCheck->setChecked(Settings::defaultValue(Settings::InputSwitch::CursorTrail).toBool());
  m_cursorTrailSeconds->setValue(Settings::defaultValue(Settings::InputSwitch::CursorTrailSeconds).toInt());
  if (!m_arrivalDefaults.isEmpty()) {
    m_arrivalPoints = m_arrivalDefaults;
    m_updatingArrival = true;
    showArrivalTarget(m_arrivalTargetName);
    m_updatingArrival = false;
  }
  updateArrivalControls();

  qDebug() << "reset to default values";
  updateControls();
  setButtonBoxEnabledButtons();
}

void SettingsDialog::setButtonBoxEnabledButtons() const
{
  const bool modified = isModified();
  m_buttonBox->enableSave(modified);
  m_buttonBox->enableReset(modified);
  m_buttonBox->enableRestoreDefaults(!isDefault());
}

SettingsDialog::~SettingsDialog() = default;
