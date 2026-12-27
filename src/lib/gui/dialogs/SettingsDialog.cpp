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

#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPoint>
#include <QSpinBox>
#include <QVBoxLayout>

using namespace deskflow::gui;

SettingsDialog::SettingsDialog(QWidget *parent, const ServerConfig &serverConfig, int startTab)
    : QDialog(parent),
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
          "Куда поставить курсор на целевом ПК при команде «Перевести курсор на …» — по кнопке, "
          "из трея или по горячей клавише. Обычный переход мышью через край экрана настройка не меняет."
      ),
      inputSwitchTab
  );
  arrivalHint->setWordWrap(true);
  m_arrivalPlace = new QComboBox(inputSwitchTab);
  m_arrivalPlace->setObjectName(QStringLiteral("comboCursorArrivalPlace"));
  auto addArrivalPreset = [this](const QString &label, int xPercent, int yPercent) {
    m_arrivalPlace->addItem(label, QPoint(xPercent, yPercent));
  };
  addArrivalPreset(QStringLiteral("Центр экрана"), 50, 50);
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

  m_arrivalCustomRow = new QWidget(inputSwitchTab);
  auto *arrivalCustomLayout = new QHBoxLayout(m_arrivalCustomRow);
  arrivalCustomLayout->setContentsMargins(12, 0, 0, 0);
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

  auto *arrivalFootHint = new QLabel(
      QStringLiteral(
          "50 % / 50 % — центр. Настройка применяется на этом ПК, когда он работает сервером. "
          "Сценарии кликов настраиваются в меню «Управление → Сценарии кликов»."
      ),
      inputSwitchTab
  );
  arrivalFootHint->setWordWrap(true);

  inputSwitchLayout->addWidget(arrivalTitle);
  inputSwitchLayout->addWidget(arrivalHint);
  inputSwitchLayout->addWidget(m_arrivalPlace);
  inputSwitchLayout->addWidget(m_arrivalCustomRow);
  inputSwitchLayout->addWidget(arrivalFootHint);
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
  setFixedHeight(height());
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

void SettingsDialog::initConnections() const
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
  connect(m_arrivalPlace, &QComboBox::currentIndexChanged, this, [this](int) {
    updateArrivalControls();
    setButtonBoxEnabledButtons();
  });
  connect(m_arrivalX, &QSpinBox::valueChanged, this, &SettingsDialog::setButtonBoxEnabledButtons);
  connect(m_arrivalY, &QSpinBox::valueChanged, this, &SettingsDialog::setButtonBoxEnabledButtons);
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
  Settings::setValue(Settings::Gui::AutoUpdateCheck, ui->cbAutoUpdate->isChecked());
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
  int arrivalMode, arrivalXPercent, arrivalYPercent;
  readArrivalSettings(arrivalMode, arrivalXPercent, arrivalYPercent);
  Settings::setValue(Settings::InputSwitch::ArrivalMode, arrivalMode);
  Settings::setValue(Settings::InputSwitch::ArrivalXPercent, arrivalXPercent);
  Settings::setValue(Settings::InputSwitch::ArrivalYPercent, arrivalYPercent);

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
  ui->cbAutoUpdate->setChecked(Settings::value(Settings::Gui::AutoUpdateCheck).toBool());
  ui->cbGuiDebug->setChecked(Settings::value(Settings::Log::GuiDebug).toBool());
  ui->cbShowVersion->setChecked(Settings::value(Settings::Gui::ShowVersionInTitle).toBool());
  ui->cbRunEnterCommand->setChecked(Settings::value(Settings::Core::EnableEnterCommand).toBool());
  ui->cbRunExitCommand->setChecked(Settings::value(Settings::Core::EnableExitCommand).toBool());
  ui->lineCommandEnter->setText(Settings::value(Settings::Core::ComputerEnterCommand).toString());
  ui->lineCommandExit->setText(Settings::value(Settings::Core::ComputerExitCommand).toString());
  m_inputSwitchMode->setCurrentIndex(m_inputSwitchMode->findData(static_cast<int>(Settings::inputSwitchMode())));
  const auto arrivalMode = Settings::cursorArrivalMode();
  const int arrivalXPercent = qBound(0, Settings::value(Settings::InputSwitch::ArrivalXPercent).toInt(), 100);
  const int arrivalYPercent = qBound(0, Settings::value(Settings::InputSwitch::ArrivalYPercent).toInt(), 100);
  m_arrivalX->setValue(arrivalXPercent);
  m_arrivalY->setValue(arrivalYPercent);
  if (arrivalMode == Settings::CursorArrivalLast) {
    m_arrivalPlace->setCurrentIndex(m_arrivalPlace->count() - 1);
  } else if (arrivalMode == Settings::CursorArrivalCenter) {
    m_arrivalPlace->setCurrentIndex(m_arrivalPlace->findData(QPoint(50, 50)));
  } else {
    int index = m_arrivalPlace->findData(QPoint(arrivalXPercent, arrivalYPercent));
    // 50/50 has a dedicated "center" item. A stored custom center is still
    // meaningfully different for isModified(), so keep the custom item.
    if (index < 0 || (arrivalXPercent == 50 && arrivalYPercent == 50)) {
      index = m_arrivalPlace->findData(QPoint(-1, -1));
    }
    m_arrivalPlace->setCurrentIndex(index);
  }
  updateArrivalControls();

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

void SettingsDialog::readArrivalSettings(int &mode, int &xPercent, int &yPercent) const
{
  const QVariant data = m_arrivalPlace->currentData();
  if (!data.isValid()) {
    mode = Settings::CursorArrivalLast;
  } else {
    const QPoint point = data.toPoint();
    if (point.x() < 0) {
      mode = Settings::CursorArrivalCustom;
    } else if (point == QPoint(50, 50)) {
      mode = Settings::CursorArrivalCenter;
    } else {
      mode = Settings::CursorArrivalCustom;
    }
  }
  xPercent = m_arrivalX->value();
  yPercent = m_arrivalY->value();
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
  m_arrivalPlace->setEnabled(arrivalEnabled);
  m_arrivalCustomRow->setEnabled(arrivalEnabled);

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
      (ui->cbAutoUpdate->isChecked() != Settings::value(Settings::Gui::AutoUpdateCheck).toBool()) ||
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
  int arrivalMode, arrivalXPercent, arrivalYPercent;
  readArrivalSettings(arrivalMode, arrivalXPercent, arrivalYPercent);
  modified = modified || arrivalMode != static_cast<int>(Settings::cursorArrivalMode()) ||
             arrivalXPercent != Settings::value(Settings::InputSwitch::ArrivalXPercent).toInt() ||
             arrivalYPercent != Settings::value(Settings::InputSwitch::ArrivalYPercent).toInt();
  return modified;
}

bool SettingsDialog::isDefault() const
{
  const auto processMode = Settings::defaultValue(Settings::Core::ProcessMode).value<Settings::ProcessMode>();
  const auto logLevelIndex =
      static_cast<int>(LogLevel::fromOption(Settings::defaultValue(Settings::Log::Level).toString()));
  int arrivalMode, arrivalXPercent, arrivalYPercent;
  readArrivalSettings(arrivalMode, arrivalXPercent, arrivalYPercent);

  return (
      (ui->sbPort->value() == Settings::defaultValue(Settings::Core::Port).toInt()) &&
      (ui->comboLogLevel->currentIndex() == logLevelIndex) &&
      (ui->groupLogToFile->isChecked() == Settings::defaultValue(Settings::Log::ToFile).toBool()) &&
      (ui->lineLogFilename->text() == Settings::defaultValue(Settings::Log::File).toString()) &&
      (ui->rbAutoHide->isChecked() == Settings::defaultValue(Settings::Gui::Autohide).toBool()) &&
      (ui->cbPreventSleep->isChecked() == Settings::defaultValue(Settings::Core::PreventSleep).toBool()) &&
      (ui->rbCloseToTray->isChecked() == Settings::defaultValue(Settings::Gui::CloseToTray).toBool()) &&
      (ui->cbElevateDaemon->isChecked() == Settings::defaultValue(Settings::Daemon::Elevate).toBool()) &&
      (ui->cbAutoUpdate->isChecked() == Settings::defaultValue(Settings::Gui::AutoUpdateCheck).toBool()) &&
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
      (arrivalMode == static_cast<int>(Settings::CursorArrivalCenter)) &&
      (arrivalXPercent == Settings::defaultValue(Settings::InputSwitch::ArrivalXPercent).toInt()) &&
      (arrivalYPercent == Settings::defaultValue(Settings::InputSwitch::ArrivalYPercent).toInt())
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
  ui->cbAutoUpdate->setChecked(Settings::defaultValue(Settings::Gui::AutoUpdateCheck).toBool());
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
  m_arrivalPlace->setCurrentIndex(m_arrivalPlace->findData(QPoint(50, 50)));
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
