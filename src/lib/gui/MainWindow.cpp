/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2024 - 2026 Chris Rizzitello <sithord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 - 2024 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2008 Volker Lanz <vl@fidra.de>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "MainWindow.h"
#include "ui_MainWindow.h"

#include "ActiveComputerIcon.h"
#include "Diagnostic.h"
#include "StyleUtils.h"

#include "dialogs/AboutDialog.h"
#include "dialogs/ClickMacroDialog.h"
#include "dialogs/ClientConfigDialog.h"
#include "dialogs/FingerprintDialog.h"
#include "dialogs/HelpDialog.h"
#include "dialogs/ServerConfigDialog.h"
#include "dialogs/SettingsDialog.h"
#include "dialogs/UpdateDialog.h"

#include "common/CursorMacro.h"
#include "common/PlatformInfo.h"
#include "common/Settings.h"
#include "common/UrlConstants.h"
#include "common/VersionInfo.h"
#include "gui/CursorArrivalEffect.h"
#include "gui/FileTransferCenter.h"
#include "gui/Messages.h"
#include "gui/ScrollLockBubble.h"
#include "gui/TlsUtility.h"
#include "gui/core/CoreProcess.h"
#include "gui/ipc/DaemonIpcClient.h"
#include "gui/widgets/LogDock.h"
#include "net/FingerprintDatabase.h"
#include "widgets/StatusBar.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkInterface>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QScreen>
#include <QScrollBar>
#include <QStandardPaths>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

#if defined(Q_OS_MACOS)
#include <ApplicationServices/ApplicationServices.h>
#endif

using namespace deskflow::gui;

MainWindow::MainWindow()
    : ui{std::make_unique<Ui::MainWindow>()},
      m_coreProcess(m_serverConfig),
      m_trayIcon{new QSystemTrayIcon(this)},
      m_guiDupeChecker{new QLocalServer(this)},
      m_daemonIpcClient{new ipc::DaemonIpcClient(this)},
      m_logDock{new LogDock(this)},
      m_statusBar{new StatusBar(this)},
      m_menuFile{new QMenu(this)},
      m_menuEdit{new QMenu(this)},
      m_menuView{new QMenu(this)},
      m_menuControl{new QMenu(this)},
      m_macroMenu{new QMenu(QStringLiteral("Сценарии кликов"), this)},
      m_menuHelp{new QMenu(this)},
      m_actionAbout{new QAction(this)},
      m_actionCheckUpdates{new QAction(this)},
      m_actionMinimize{new QAction(this)},
      m_actionQuit{new QAction(this)},
      m_actionTrayQuit{new QAction(this)},
      m_actionRestore{new QAction(this)},
      m_actionSettings{new QAction(this)},
      m_actionStartCore{new QAction(this)},
      m_actionRestartCore{new QAction(this)},
      m_actionStopCore{new QAction(this)},
      m_actionShowHelp{new QAction(this)},
      m_actionFileTransfers{new QAction(this)},
      m_actionTakeControl{new QAction(this)},
      m_actionPauseAuto{new QAction(this)},
      m_actionInputSwitchSettings{new QAction(this)},
      m_networkMonitor{new NetworkMonitor(this)}
{
  ui->setupUi(this);
  setupActiveComputerBar();
  setupInputSwitchBar();
  setupCursorLockBanner();
  m_cursorLockBubble = new ScrollLockBubble();
  connect(this, &QObject::destroyed, m_cursorLockBubble, &QObject::deleteLater);
  m_cursorArrivalEffect = new CursorArrivalEffect();
  connect(this, &QObject::destroyed, m_cursorArrivalEffect, &QObject::deleteLater);

  setWindowIcon(QIcon::fromTheme(kRevFqdnName));

  addDockWidget(Qt::BottomDockWidgetArea, m_logDock);

  // Setup Actions
  m_actionAbout->setMenuRole(QAction::AboutRole);
  m_actionAbout->setIcon(QIcon::fromTheme(QIcon::ThemeIcon::HelpAbout));

  m_actionMinimize->setIcon(QIcon::fromTheme(QStringLiteral("window-minimize-pip")));
  m_actionRestore->setIcon(QIcon::fromTheme(QStringLiteral("window-restore-pip")));

  if (!deskflow::platform::isWindows()) {
    m_actionQuit->setShortcut(QKeySequence::Quit);
    m_actionTrayQuit->setShortcut(QKeySequence::Quit);
  }

  m_actionQuit->setIcon(QIcon::fromTheme("application-exit"));
  m_actionQuit->setMenuRole(QAction::QuitRole);

  m_actionTrayQuit->setIcon(QIcon::fromTheme("application-exit"));
  m_actionTrayQuit->setMenuRole(QAction::NoRole);

  m_actionSettings->setIcon(QIcon::fromTheme(QStringLiteral("configure")));
  m_actionSettings->setMenuRole(QAction::PreferencesRole);
  m_actionSettings->setShortcut(QKeySequence::Preferences);

  m_actionStartCore->setIcon(QIcon::fromTheme(QStringLiteral("system-run")));
  m_actionStartCore->setMenuRole(QAction::NoRole);

  m_actionRestartCore->setVisible(false);
  m_actionRestartCore->setIcon(QIcon::fromTheme(QStringLiteral("view-refresh")));
  m_actionRestartCore->setMenuRole(QAction::NoRole);

  m_actionStopCore->setIcon(QIcon::fromTheme(QIcon::ThemeIcon::ProcessStop));
  m_actionStopCore->setMenuRole(QAction::NoRole);

  m_actionShowHelp->setIcon(QIcon::fromTheme(QStringLiteral("question")));
  m_actionShowHelp->setMenuRole(QAction::NoRole);
  m_actionShowHelp->setShortcut(QKeySequence::HelpContents);
  m_actionFileTransfers->setIcon(QIcon::fromTheme(QStringLiteral("mail-attachment")));
  m_actionFileTransfers->setMenuRole(QAction::NoRole);
  m_actionTakeControl->setIcon(QIcon::fromTheme(QStringLiteral("input-mouse")));
  m_actionTakeControl->setMenuRole(QAction::NoRole);
  m_actionTakeControl->setVisible(false);
  m_actionPauseAuto->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-pause")));
  m_actionPauseAuto->setMenuRole(QAction::NoRole);
  m_actionPauseAuto->setVisible(false);
  m_actionInputSwitchSettings->setIcon(QIcon::fromTheme(QStringLiteral("configure")));
  m_actionInputSwitchSettings->setMenuRole(QAction::NoRole);

  // Setup the Instance Checking
  // In case of a previous crash remove first
  QLocalServer::removeServer(m_guiSocketName);
  m_guiDupeChecker->listen(m_guiSocketName);

  createMenuBar();
  setupControls();
  updateText();
  connectSlots();
  setupTrayIcon();
  updateComputerName();
  setHelpFilePath();

  qDebug().noquote() << "active settings path:" << Settings::settingsPath();

  // Force generation of a certificate on the host
  if (TlsUtility::isEnabled()) {
    if (Settings::value(Settings::Security::KeySize).toInt() < 2048) {
      QMessageBox::information(
          this, kAppName,
          tr("Your current TLS key is smaller than the minimum allowed size, A new key 2048-bit key will be generated.")
      );
      Settings::setValue(Settings::Security::KeySize, 2048);
    }
    if (!TlsUtility::isCertValid()) {
      generateCertificate();
    } else {
      m_fingerprint = {QCryptographicHash::Sha256, TlsUtility::certFingerprint()};
    }
  }

  applyConfig();
  m_statusBar->setSecurityIcon(TlsUtility::isEnabled());
  restoreWindow();

#ifdef Q_OS_MACOS
  // Route native quits (Cmd+Q / Apple menu Quit / Dock "Quit") to the usual close-to-tray decision instead.
  installQuitHandler([this] { return !maybeHideToTray(); });
#endif
}
MainWindow::~MainWindow()
{
  // Stop network monitoring
  if (m_networkMonitor) {
    m_networkMonitor->stopMonitoring();
  }

  m_guiDupeChecker->close();
  m_coreProcess.cleanup();
}

void MainWindow::restoreWindow()
{
  auto windowGeometry = Settings::value(Settings::Gui::WindowGeometry).toRect();
  const auto totalGeometry = QGuiApplication::primaryScreen()->availableGeometry();
  if (!windowGeometry.isValid()) {
    adjustSize();
    windowGeometry = geometry();
  } else {
    setGeometry(windowGeometry);
  }
  m_expandedSize = geometry().size();

  if (!totalGeometry.contains(windowGeometry)) {
    QRect screenGeometry = QGuiApplication::primaryScreen()->geometry();
    move(screenGeometry.center() - rect().center());
  }

  if (!Settings::value(Settings::Gui::LogExpanded).toBool())
    setFixedSize(size());
}

void MainWindow::setupControls()
{
  secureSocket(false);

  ui->btnConfigureServer->setIcon(QIcon::fromTheme(QStringLiteral("configure")));
  ui->btnConfigureClient->setIcon(QIcon::fromTheme(QStringLiteral("configure")));

  if (Settings::value(Settings::Core::LastVersion).toString() != kVersion) {
    Settings::setValue(Settings::Core::LastVersion, kVersion);
  }

  if (!Settings::value(Settings::Gui::LogExpanded).toBool()) {
    m_logDock->hide();
  }

  ui->serverOptions->setVisible(false);
  ui->clientOptions->setVisible(false);

  const auto coreMode = Settings::value(Settings::Core::CoreMode).value<Settings::CoreMode>();
  ui->rbModeClient->setChecked(coreMode == Settings::CoreMode::Client);
  ui->rbModeServer->setChecked(coreMode == Settings::CoreMode::Server);

  ui->lineEditName->setValidator(new QRegularExpressionValidator(m_nameRegEx, this));
  ui->lineEditName->setVisible(false);
  ui->lineEditName->installEventFilter(this);

  if (deskflow::platform::isMac()) {
    ui->rbModeServer->setAttribute(Qt::WA_MacShowFocusRect, false);
    ui->rbModeClient->setAttribute(Qt::WA_MacShowFocusRect, false);
    ui->btnSaveServerConfig->setFixedWidth(ui->btnSaveServerConfig->height());
  } else {
    ui->btnSaveServerConfig->setIconSize(QSize(22, 22));
  }
  setStatusBar(m_statusBar);
}

//////////////////////////////////////////////////////////////////////////////
// Begin slots
//////////////////////////////////////////////////////////////////////////////

// remember: using queued connection allows the render loop to run before
// executing the slot. the default is to instantly call the slot when the
// signal is emitted from the thread that owns the receiver's object.
void MainWindow::connectSlots()
{
  connect(Settings::instance(), &Settings::serverSettingsChanged, this, &MainWindow::serverConfigSaving);
  connect(Settings::instance(), &Settings::settingsChanged, this, &MainWindow::settingsChanged);

  connect(&m_coreProcess, &CoreProcess::error, this, &MainWindow::coreProcessError);
  connect(&m_coreProcess, &CoreProcess::logLine, this, &MainWindow::handleLogLine);
  connect(
      &m_coreProcess, &CoreProcess::processStateChanged, this, &MainWindow::coreProcessStateChanged,
      Qt::QueuedConnection
  );
  connect(&m_coreProcess, &CoreProcess::connectionStateChanged, this, &MainWindow::coreConnectionStateChanged);
  connect(&m_coreProcess, &CoreProcess::secureSocket, this, &MainWindow::secureSocket);
  connect(
      &m_coreProcess, &CoreProcess::daemonIpcClientConnectionFailed, this, &MainWindow::daemonIpcClientConnectionFailed
  );
  connect(&m_coreProcess, &CoreProcess::securityLevelChanged, m_statusBar, &StatusBar::setSecurityLevel);

  connect(m_actionAbout, &QAction::triggered, this, &MainWindow::openAboutDialog);
  connect(m_actionCheckUpdates, &QAction::triggered, this, [this] { openUpdateDialog(true); });
  connect(m_actionMinimize, &QAction::triggered, this, &MainWindow::hide);

  connect(m_actionQuit, &QAction::triggered, this, &MainWindow::close);
  connect(m_actionTrayQuit, &QAction::triggered, this, &MainWindow::close);
  connect(m_actionRestore, &QAction::triggered, this, &MainWindow::showAndActivate);
  connect(m_actionSettings, &QAction::triggered, this, &MainWindow::openSettings);
  connect(m_actionInputSwitchSettings, &QAction::triggered, this, &MainWindow::openInputSwitchSettings);
  connect(m_actionStartCore, &QAction::triggered, this, &MainWindow::startCore);
  connect(m_actionRestartCore, &QAction::triggered, this, &MainWindow::resetCore);
  connect(m_actionStopCore, &QAction::triggered, this, &MainWindow::stopCore);
  connect(m_actionShowHelp, &QAction::triggered, this, &MainWindow::showHelpViewer);
  connect(m_actionFileTransfers, &QAction::triggered, this, &MainWindow::showFileTransferCenter);
  connect(m_actionTakeControl, &QAction::triggered, this, [this] {
    if (m_coreProcess.mode() == Settings::CoreMode::Server) {
      qInfo("hand over control requested from the tray");
      m_coreProcess.offerRoleSwap();
    } else {
      qInfo("take control requested from the tray");
      m_coreProcess.requestRoleSwap();
    }
  });
  connect(m_actionPauseAuto, &QAction::triggered, this, &MainWindow::pauseAutoSwitch);
  m_autoPauseTimer = new QTimer(this);
  m_autoPauseTimer->setSingleShot(true);
  connect(m_autoPauseTimer, &QTimer::timeout, this, &MainWindow::resumeAutoSwitch);

  // Mac os tray will only show a menu
  if (!deskflow::platform::isMac())
    connect(m_trayIcon, &QSystemTrayIcon::activated, this, &MainWindow::trayIconActivated);

  connect(&m_coreProcess, &CoreProcess::connectedClientsChanged, this, &MainWindow::serverClientsChanged);
  connect(&m_coreProcess, &CoreProcess::activeComputerChanged, this, &MainWindow::handleActiveComputerChanged);
  connect(&m_coreProcess, &CoreProcess::monitorLayoutsChanged, this, &MainWindow::handleMonitorLayouts);
  connect(&m_coreProcess, &CoreProcess::cursorLockChanged, this, &MainWindow::handleCursorLockChanged);
  connect(&m_coreProcess, &CoreProcess::cursorLockBlocked, this, &MainWindow::showCursorLockBubble);
  connect(&m_coreProcess, &CoreProcess::cursorArrival, this, &MainWindow::showCursorArrivalEffect);
  connect(&m_coreProcess, &CoreProcess::roleSwapRequested, this, &MainWindow::handleRoleSwap);
  connect(&m_coreProcess, &CoreProcess::unrecognisedClient, this, &MainWindow::handleUnrecognisedClient);
  connect(&m_coreProcess, &CoreProcess::connectionRefused, this, &MainWindow::handleConnectionRefused);
  connect(&m_coreProcess, &CoreProcess::retryIn, this, &MainWindow::updateTimeoutDelay);
  connect(&m_coreProcess, &CoreProcess::peerFingerprint, this, &MainWindow::handlePeerFingerprint);
  connect(&m_coreProcess, &CoreProcess::missingKeyboardLayouts, this, &MainWindow::handleMissingKeyboardLayouts);
  connect(&m_coreProcess, &CoreProcess::fileTransferStatusChanged, this, &MainWindow::handleFileTransferStatus);
  connect(&m_coreProcess, &CoreProcess::fileTransferJobsChanged, this, &MainWindow::handleFileTransferJobs);

  // The core is not running yet while connectSlots() constructs the window. The state
  // change handler rewires this button to Stop only after CoreProcess actually starts;
  // an auto-start that is skipped (no mode / no server address yet) must leave Start
  // available instead of wiring the button to a no-op Stop action.
  connect(ui->btnToggleCore, &QPushButton::clicked, m_actionStartCore, &QAction::trigger, Qt::UniqueConnection);

  connect(ui->btnRestartCore, &QPushButton::clicked, this, &MainWindow::resetCore);

  connect(ui->lineHostname, &QLineEdit::returnPressed, ui->btnRestartCore, &QPushButton::click);
  connect(ui->lineHostname, &QLineEdit::textChanged, this, &MainWindow::remoteHostChanged);

  connect(ui->btnSaveServerConfig, &QPushButton::clicked, this, &MainWindow::saveServerConfig);
  connect(ui->btnConfigureServer, &QPushButton::clicked, this, [this] { showConfigureServer(""); });
  connect(ui->btnConfigureClient, &QPushButton::clicked, this, [this] { showConfigureClient(); });
  connect(ui->lblComputerName, &QLabel::linkActivated, this, &MainWindow::openSettings);

  connect(ui->rbModeServer, &QRadioButton::toggled, this, &MainWindow::coreModeToggled);
  connect(ui->rbModeClient, &QRadioButton::toggled, this, &MainWindow::coreModeToggled);

  connect(m_logDock->toggleViewAction(), &QAction::toggled, this, &MainWindow::toggleLogVisible);

  connect(m_statusBar, &StatusBar::requestShowMyFingerprints, this, &MainWindow::showMyFingerprint);
  connect(m_statusBar, &StatusBar::requestUpdateVersion, this, [this] { openUpdateDialog(false); });
  connect(m_statusBar, &StatusBar::requestShowFileTransferCenter, this, &MainWindow::showFileTransferCenter);
  connect(&m_updateManager, &UpdateManager::updateAvailable, this, [this](const QString &version) {
    qInfo("GitHub update %s is available (installed %s)", qPrintable(version), kVersion);
    m_statusBar->updateFound(version);
  });

  connect(m_guiDupeChecker, &QLocalServer::newConnection, this, &MainWindow::showAndActivate);

  connect(ui->btnEditName, &QPushButton::clicked, this, &MainWindow::showHostNameEditor);

  connect(ui->lineEditName, &QLineEdit::editingFinished, this, &MainWindow::setHostName);

  connect(m_networkMonitor, &NetworkMonitor::ipAddressesChanged, this, &MainWindow::updateIpLabel);
}

void MainWindow::toggleLogVisible(bool visible)
{
  // When the main window is hidden e.g. close to tray / minimized), this also triggers the log visibility toggle,
  // but we don't want to hide the log in this case since we would need to un-hide it when the window is shown again.
  if (!isVisible() || isMinimized()) {
    qDebug() << "not toggling log, window not visible";
    return;
  }

  setFixedSize(16777215, 16777215);
  Settings::setValue(Settings::Gui::LogExpanded, visible);
  if (visible) {
    if (m_logDock->isFloating()) {
      adjustSize();
      setFixedSize(size());
    } else {
      QTimer::singleShot(15, this, [&] { resize(m_expandedSize); });
    }
  } else {
    if (!m_logDock->isFloating()) {
      m_expandedSize = geometry().size();
    }
    m_logDock->hide();
    if (!m_logDock->isFloating()) {
      adjustSize();
    }
    setFixedSize(size());
  }
  Settings::setValue(Settings::Gui::WindowGeometry, geometry());
}

void MainWindow::settingsChanged(const QString &key)
{
  if (key == Settings::Log::Level) {
    m_coreProcess.applyLogLevel();
    return;
  }

  if (key == Settings::Core::ComputerName)
    updateComputerName();

  if ((key == Settings::Security::Certificate) || (key == Settings::Security::KeySize) ||
      (key == Settings::Security::TlsEnabled) || (key == Settings::Security::CheckPeers)) {
    if (TlsUtility::isEnabled()) {
      if (!TlsUtility::isCertValid()) {
        qWarning() << tr("invalid certificate, generating a new one");
        TlsUtility::generateCertificate();
      }
      m_fingerprint = {QCryptographicHash::Sha256, TlsUtility::certFingerprint()};
      updateFingerprintButton();
    }
    updateSecurityIcon(m_statusBar->securityIconVisible());
    return;
  }
}

void MainWindow::serverConfigSaving()
{
  m_serverConfig.commit();
}

void MainWindow::trayIconActivated(QSystemTrayIcon::ActivationReason reason)
{
  if (reason != QSystemTrayIcon::Trigger)
    return;
  isVisible() ? hide() : showAndActivate();
}

void MainWindow::coreProcessError(CoreProcess::Error error)
{
  if (error == CoreProcess::Error::AddressMissing) {
    QMessageBox::warning(
        this, tr("Address missing"), tr("Please enter the hostname or IP address of the other computer.")
    );
  } else if (error == CoreProcess::Error::StartFailed) {
    show();
    auto message = tr("The Core executable could not be started.\n"
                      "Please check if you have sufficient permissions to run %1.")
                       .arg(kCoreBinName);

    if (Settings::value(Settings::Core::CoreMode) == Settings::CoreMode::Server) {
      const auto mode = Settings::value(Settings::Server::ExternalConfig).toBool() ? tr("read") : tr("read and write");
      message.append(tr("\nAdditionally, check you are able to %1 the server config file: %2")
                         .arg(mode, Settings::serverConfigFile()));
    }
    QMessageBox::warning(this, kAppName, message);
  }
}

void MainWindow::startCore()
{
  // Save current IP state when server starts
  if (m_coreProcess.mode() == CoreMode::Server && Settings::value(Settings::Core::Interface).toString().isEmpty()) {
    m_serverStartIPs = NetworkMonitor::validAddresses();
    m_serverStartSuggestedIP = m_serverStartIPs.isEmpty() ? "" : m_serverStartIPs.first();
  }

  m_actionStartCore->setVisible(false);
  m_actionRestartCore->setVisible(true);
  m_coreProcess.start();
}

void MainWindow::stopCore()
{
  qDebug() << "stopping core process";
  ++m_roleSwapStartGeneration;
  if (!m_roleSwapRole.isEmpty()) {
    qWarning("role swap: cancelled by manual stop");
    m_roleSwapRole.clear();
    if (m_roleSwapTimer != nullptr)
      m_roleSwapTimer->stop();
  }
  m_coreProcess.stop();
  updateSwitchMenu();
  m_actionStartCore->setVisible(true);
  m_actionRestartCore->setVisible(false);
}

void MainWindow::clearSettings()
{
  qDebug() << "clearing settings";

  m_networkMonitor->stopMonitoring();

  disconnect(&m_coreProcess, nullptr, this, nullptr);
  disconnect(m_guiDupeChecker, nullptr, this, nullptr);
  disconnect(m_trayIcon, nullptr, this, nullptr);
  disconnect(m_logDock->toggleViewAction(), nullptr, this, nullptr);

  m_coreProcess.stop();
  m_coreProcess.clearSettings();

  m_saveOnExit = false;
  diagnostic::clearSettings(true);
}

bool MainWindow::saveServerConfig()
{
  QString fileName = QFileDialog::getSaveFileName(this, tr("Save server configuration as..."));

  if (!fileName.isEmpty() && !m_serverConfig.save(fileName)) {
    QMessageBox::warning(this, tr("Save failed"), tr("Could not save server configuration to file."));
    return true;
  }

  return false;
}

void MainWindow::openAboutDialog()
{
  AboutDialog about(this);
  about.exec();
}

void MainWindow::openUpdateDialog(bool checkFirst)
{
  const auto state = m_updateManager.state();
  if (checkFirst && !m_updateManager.isBusy() && state != UpdateManager::State::Available &&
      state != UpdateManager::State::ReadyToInstall) {
    m_updateManager.checkForUpdates();
  }

  UpdateDialog dialog(&m_updateManager, this);
  connect(&dialog, &UpdateDialog::restartRequested, this, [this] { QTimer::singleShot(0, this, &MainWindow::close); });
  dialog.exec();
}

void MainWindow::checkForGitHubUpdates()
{
  if (Settings::value(Settings::Gui::GitHubUpdateCheck).toBool())
    m_updateManager.checkForUpdates();
}

void MainWindow::openSettings()
{
  openSettingsTab(0);
}

void MainWindow::openInputSwitchSettings()
{
  openSettingsTab(1);
}

void MainWindow::openSettingsTab(int tabIndex)
{
  const auto monitorLayouts = m_coreProcess.mode() == Settings::CoreMode::Server
                                  ? m_monitorLayouts
                                  : QList<deskflow::cursors::ComputerMonitors>{};
  auto dialog = SettingsDialog(this, m_serverConfig, tabIndex, monitorLayouts);

  connect(&dialog, &SettingsDialog::requestRemoveAllSettings, this, &MainWindow::clearSettings, Qt::UniqueConnection);
  if (dialog.exec() == QDialog::Accepted) {
    if (m_autoPaused) {
      m_autoPaused = false;
      if (m_autoPauseTimer != nullptr) {
        m_autoPauseTimer->stop();
      }
    }
    Settings::save();
    disconnect(&dialog, &SettingsDialog::requestRemoveAllSettings, nullptr, nullptr);

    applyConfig();
    updateSwitchMenu();

    if (m_coreProcess.isStarted()) {
      m_coreProcess.restart();
    }
  }
}

void MainWindow::resetCore()
{
  m_coreProcess.restart();
}

void MainWindow::showMyFingerprint()
{
  FingerprintDialog fingerprintDialog(this, m_fingerprint);
  fingerprintDialog.exec();
}

void MainWindow::coreModeToggled(bool checked)
{
  // this method is called when rbClient or rbServer toggles
  // with both being in the same group one must be turned on if the other is turned off
  // only react to toggle on to avoid calling everything twice when the user switches modes
  if (!checked)
    return;
  ++m_roleSwapStartGeneration;
  if (!m_roleSwapRole.isEmpty()) {
    qWarning("role swap: cancelled by changing the mode");
    m_roleSwapRole.clear();
    if (m_roleSwapTimer != nullptr)
      m_roleSwapTimer->stop();
  }

  Settings::CoreMode mode = Settings::CoreMode::None;

  if (ui->rbModeServer->isChecked())
    mode = Settings::CoreMode::Server;
  if (ui->rbModeClient->isChecked())
    mode = Settings::CoreMode::Client;

  qDebug() << QStringLiteral("change mode to: %1").arg(QVariant::fromValue(mode).toString());

  if (m_coreProcess.isStarted() && m_coreProcess.mode() != mode)
    m_coreProcess.stop();
  m_coreProcess.setMode(mode);

  Settings::setValue(Settings::Core::CoreMode, mode);
  Settings::save();

  updateModeControls();
  updateSwitchMenu();
}

void MainWindow::updateModeControls()
{
  const auto mode = m_coreProcess.mode();
  const bool isServer = mode == Settings::CoreMode::Server;
  const bool isClient = mode == Settings::CoreMode::Client;

  ui->serverOptions->setVisible(isServer);
  ui->clientOptions->setVisible(isClient);
  ui->lblNoMode->setVisible(!isServer && !isClient);
  toggleCanRunCore(canRunCore());

  ui->lblIpAddresses->setVisible(
      (isClient && !Settings::value(Settings::Core::Interface).toString().isEmpty()) || isServer
  );

  if (ui->lblIpAddresses->isVisible())
    updateNetworkInfo();

  if (isServer) {
    m_networkMonitor->startMonitoring();
  } else {
    m_networkMonitor->stopMonitoring();
  }

  if (isServer || isClient)
    updateModeControlLabels();
}

void MainWindow::updateModeControlLabels()
{
  const bool isServer = m_coreProcess.mode() == CoreMode::Server;
  const bool isStarted = m_coreProcess.isStarted();

  QString startText;
  QString stopText;
  QIcon startIcon;
  QIcon stopIcon;

  if (isServer) {
    startText = tr("Start");
    stopText = tr("Stop");
    startIcon = QIcon::fromTheme(QStringLiteral("system-run"));
    stopIcon = QIcon::fromTheme(QIcon::ThemeIcon::ProcessStop);
  } else {
    startText = tr("Connect");
    stopText = tr("Disconnect");
    startIcon = QIcon::fromTheme(QStringLiteral("network-connect"));
    stopIcon = QIcon::fromTheme(QStringLiteral("network-disconnect"));
  }

  m_actionStartCore->setText(startText);
  m_actionStartCore->setIcon(startIcon);
  m_actionStopCore->setText(stopText);
  m_actionStopCore->setIcon(stopIcon);

  if (isStarted) {
    ui->btnToggleCore->setText(stopText);
    ui->btnToggleCore->setIcon(stopIcon);
  } else {
    ui->btnToggleCore->setText(startText);
    ui->btnToggleCore->setIcon(startIcon);
  }
}

void MainWindow::updateSecurityIcon(bool visible)
{
  m_statusBar->setSecurityIconVisible(visible);
  if (!visible)
    return;
  m_statusBar->setSecurityIcon(TlsUtility::isEnabled());
}

void MainWindow::updateNetworkInfo()
{
  const auto mode = m_coreProcess.mode();
  if (mode == CoreMode::None) {
    return;
  }

  if (mode == CoreMode::Server)
    updateIpLabel(NetworkMonitor::validAddresses());
  else
    updateIpLabel({Settings::value(Settings::Core::Interface).toString()});
}

void MainWindow::serverConnectionConfigureClient(const QString &clientName)
{
  m_serverConfigDialogVisible = true;
  ServerConfigDialog dialog(this, m_serverConfig);
  if (dialog.addClient(clientName) && dialog.exec() == QDialog::Accepted) {
    m_coreProcess.restart();
  }
  m_serverConfigDialogVisible = false;
}

//////////////////////////////////////////////////////////////////////////////
// End slots
//////////////////////////////////////////////////////////////////////////////

void MainWindow::open()
{
  if (!Settings::value(Settings::Gui::Autohide).toBool())
    showAndActivate();
  else if (deskflow::platform::isMac())
    // macOS to call hide after this function ends
    QTimer::singleShot(1, this, &MainWindow::hide);
  else
    hide();

  // if a critical error was shown just before the main window (i.e. on app
  // load), it will be hidden behind the main window. therefore we need to raise
  // it up in front of the main window.
  // HACK: because the `onShown` event happens just as the window is shown, the
  // message box has a chance of being raised under the main window. to solve
  // this we delay the error dialog raise by a split second. this seems a bit
  // hacky and fragile, so maybe there's a better approach.
  const auto kCriticalDialogDelay = 100;
  QTimer::singleShot(kCriticalDialogDelay, this, &messages::raiseCriticalDialog);

  if (Settings::value(Settings::Gui::GitHubUpdateCheck).toBool()) {
    QTimer::singleShot(1500, this, &MainWindow::checkForGitHubUpdates);
  } else {
    qDebug() << "skipping GitHub update check, disabled";
  }

  if (Settings::value(Settings::Gui::AutoStartCore).toBool()) {
    if (m_coreProcess.mode() == CoreMode::None)
      return;
    if (ui->rbModeClient->isChecked() && ui->lineHostname->text().isEmpty())
      return;
    startCore();
  }
}

void MainWindow::createMenuBar()
{
  m_menuFile->addAction(m_actionStartCore);
  m_menuFile->addAction(m_actionRestartCore);
  m_menuFile->addAction(m_actionStopCore);
  m_menuFile->addSeparator();
  m_menuFile->addAction(m_actionQuit);

  m_menuEdit->addAction(m_actionSettings);

  m_menuView->addAction(m_actionFileTransfers);
  m_menuView->addAction(m_logDock->toggleViewAction());

  m_menuControl->addAction(m_actionTakeControl);
  m_menuControl->addAction(m_actionPauseAuto);
  m_menuControl->addSeparator();
  m_menuControl->addAction(m_actionInputSwitchSettings);
  m_menuControl->addSeparator();
  m_menuControl->addMenu(m_macroMenu);

  m_menuHelp->addAction(m_actionCheckUpdates);
  m_menuHelp->addSeparator();
  m_menuHelp->addAction(m_actionAbout);
  m_menuHelp->addAction(m_actionShowHelp);

  auto menuBar = new QMenuBar(this);
  menuBar->addMenu(m_menuFile);
  menuBar->addMenu(m_menuEdit);
  menuBar->addMenu(m_menuView);
  menuBar->addMenu(m_menuControl);
  menuBar->addMenu(m_menuHelp);

  setMenuBar(menuBar);
  updateMacroMenu();
}

void MainWindow::setupTrayIcon()
{
  auto trayMenu = new QMenu(this);
  trayMenu->addActions(
      {m_actionStartCore, m_actionRestartCore, m_actionStopCore, m_actionFileTransfers, m_actionMinimize,
       m_actionRestore, m_actionTrayQuit}
  );
  trayMenu->insertAction(trayMenu->actions().constFirst(), m_actionTakeControl);
  trayMenu->insertMenu(m_actionTakeControl, m_macroMenu);
  trayMenu->insertAction(m_actionTakeControl, m_actionPauseAuto);
  trayMenu->insertSeparator(m_actionMinimize);
  trayMenu->insertSeparator(m_actionTrayQuit);
  m_trayIcon->setContextMenu(trayMenu);
  m_trayMenu = trayMenu;

  setTrayIcon();
  m_trayIcon->show();
}

void MainWindow::handleActiveComputerChanged(const QString &active, const QStringList &computers)
{
  qInfo().noquote() << "active computer:" << (active.isEmpty() ? QStringLiteral("(none)") : active)
                    << "computers:" << computers.join(QStringLiteral(", "));

  if (m_roleSwapRole == QStringLiteral("server") && computers.size() >= 2) {
    finishRoleSwap();
  }

  if (active == m_activeComputer && computers == m_computers) {
    // The active computer can stay the same across a swap (the user was already
    // on the other PC). Still refresh the tray action now that the swap has ended.
    updateSwitchMenu();
    return;
  }

  m_activeComputer = active;
  m_computers = computers;
  updateSwitchMenu();
  updateActiveComputerBar();
  setTrayIcon();
}

void MainWindow::handleMonitorLayouts(const QString &json)
{
  m_monitorLayouts = deskflow::cursors::computerMonitorsFromJson(json);
}

void MainWindow::updateSwitchMenu()
{
  if (m_trayMenu == nullptr)
    return;

  updateMacroMenu();

  for (auto *action : std::as_const(m_switchActions)) {
    m_trayMenu->removeAction(action);
    action->deleteLater();
  }
  m_switchActions.clear();
  const auto mode = m_coreProcess.mode();
  const bool canTakeControl = Settings::inputSwitchAvailable() && mode != Settings::CoreMode::None &&
                              !m_activeComputer.isEmpty() && m_computers.size() == 2 && m_roleSwapRole.isEmpty();
  m_actionTakeControl->setVisible(canTakeControl);
  m_actionTakeControl->setEnabled(canTakeControl);
  if (mode == Settings::CoreMode::Server) {
    m_actionTakeControl->setText(QStringLiteral("Отдать управление (сервером станет другой ПК)"));
  } else {
    m_actionTakeControl->setText(QStringLiteral("Забрать управление сюда (стать сервером)"));
  }
  const bool canPauseAuto =
      m_autoPaused || (Settings::inputSwitchMode() == Settings::InputSwitchAuto && Settings::inputSwitchAvailable() &&
                       mode == Settings::CoreMode::Client && m_coreProcess.isStarted() && m_roleSwapRole.isEmpty());
  m_actionPauseAuto->setVisible(canPauseAuto);
  m_actionPauseAuto->setEnabled(canPauseAuto);
  m_actionPauseAuto->setText(
      m_autoPaused ? QStringLiteral("Возобновить автоматическое управление")
                   : QStringLiteral("Приостановить авто на 10 минут")
  );
  updateInputSwitchBar();

  // nothing to switch between until another computer is connected
  if (m_activeComputer.isEmpty() || m_computers.size() < 2)
    return;

  auto describe = [](const QString &name, const QString &platform) {
    const auto label = platformLabel(platform);
    return label.isEmpty() ? name : QStringLiteral("%1 (%2)").arg(name, label);
  };

  QString activePlatform;
  for (const auto &entry : std::as_const(m_computers)) {
    if (entry.section('|', 0, 0) == m_activeComputer)
      activePlatform = entry.section('|', 1);
  }

  auto *header =
      new QAction(QStringLiteral("Курсор сейчас на: %1").arg(describe(m_activeComputer, activePlatform)), m_trayMenu);
  header->setEnabled(false);
  m_switchActions.append(header);

  for (const auto &entry : std::as_const(m_computers)) {
    const auto name = entry.section('|', 0, 0);
    const auto platform = entry.section('|', 1);
    auto *action = new QAction(QStringLiteral("Перевести курсор на %1").arg(describe(name, platform)), m_trayMenu);
    action->setCheckable(true);
    action->setChecked(name == m_activeComputer);
    connect(action, &QAction::triggered, this, [this, action, name] {
      if (name == m_activeComputer) {
        action->setChecked(true);
        return;
      }
      qInfo().noquote() << "switch to computer requested from tray menu:" << name;
      m_coreProcess.requestSwitchToComputer(name);
    });
    m_switchActions.append(action);
  }

  auto *separator = new QAction(m_trayMenu);
  separator->setSeparator(true);
  m_switchActions.append(separator);

  const auto existing = m_trayMenu->actions();
  m_trayMenu->insertActions(existing.isEmpty() ? nullptr : existing.first(), m_switchActions);
}

void MainWindow::updateMacroMenu()
{
  if (m_macroMenu == nullptr) {
    return;
  }

  m_macroMenu->clear();
  const auto macros = deskflow::cursors::macrosFromSettings(Settings::value(Settings::InputSwitch::Macros).toString());
  const bool canRun = Settings::inputSwitchAvailable() && m_coreProcess.isStarted() && !m_activeComputer.isEmpty() &&
                      m_computers.size() == 2 && m_roleSwapRole.isEmpty();

  if (macros.isEmpty()) {
    auto *empty = m_macroMenu->addAction(QStringLiteral("Сценариев пока нет"));
    empty->setEnabled(false);
  } else {
    if (!canRun) {
      QString why;
      if (!Settings::inputSwitchAvailable()) {
        why = QStringLiteral("включите быструю смену сервера");
      } else if (!m_coreProcess.isStarted()) {
        why = QStringLiteral("запустите Deskflow");
      } else if (m_computers.size() != 2) {
        why = QStringLiteral("нужны ровно два подключённых компьютера");
      } else if (!m_roleSwapRole.isEmpty()) {
        why = QStringLiteral("идёт смена ролей — подождите");
      } else {
        why = QStringLiteral("нужен активный компьютер");
      }
      auto *reason = m_macroMenu->addAction(QStringLiteral("Недоступно: %1").arg(why));
      reason->setEnabled(false);
      m_macroMenu->addSeparator();
    }

    for (const auto &macro : macros) {
      auto *action = m_macroMenu->addAction(
          QStringLiteral("Выполнить: %1").arg(QString(macro.name).replace('&', QStringLiteral("&&")))
      );
      action->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-start")));
      action->setEnabled(canRun);
      const auto payload = deskflow::cursors::macroToPayload(macro);
      connect(action, &QAction::triggered, this, [this, payload] { m_coreProcess.runClickMacro(payload); });
    }
  }

  m_macroMenu->addSeparator();
  auto *settings = m_macroMenu->addAction(QStringLiteral("Настроить сценарии кликов…"));
  connect(settings, &QAction::triggered, this, &MainWindow::openClickMacros);
}

void MainWindow::openClickMacros()
{
  const auto macros = deskflow::cursors::macrosFromSettings(Settings::value(Settings::InputSwitch::Macros).toString());
  const bool canRunNow = Settings::inputSwitchAvailable() && m_coreProcess.isStarted() && !m_activeComputer.isEmpty() &&
                         m_computers.size() == 2 && m_roleSwapRole.isEmpty();
  ClickMacroDialog dialog(
      this, macros, canRunNow, m_monitorLayouts, Settings::value(Settings::Core::ComputerName).toString()
  );
  if (dialog.exec() != QDialog::Accepted) {
    return;
  }

  const auto edited = dialog.macros();
  Settings::setValue(Settings::InputSwitch::Macros, deskflow::cursors::macrosToSettings(edited));
  Settings::save();
  updateMacroMenu();

  const int runIndex = dialog.runMacroAfterSave();
  if (runIndex >= 0 && runIndex < edited.size()) {
    m_coreProcess.runClickMacro(deskflow::cursors::macroToPayload(edited.at(runIndex)));
  }
}

void MainWindow::pauseAutoSwitch()
{
  if (m_autoPaused) {
    resumeAutoSwitch();
    return;
  }
  if (Settings::inputSwitchMode() != Settings::InputSwitchAuto || !Settings::inputSwitchAvailable() ||
      !m_coreProcess.isStarted()) {
    return;
  }
  // Manual is the supported "auto is off for now" state: manual switching remains
  // available, but the motion detector stops initiating swaps after the restart.
  Settings::setValue(Settings::InputSwitch::Mode, Settings::InputSwitchManual);
  Settings::save();
  m_autoPaused = true;
  if (m_autoPauseTimer != nullptr) {
    m_autoPauseTimer->start(10 * 60 * 1000);
  }
  m_coreProcess.restart();
  updateSwitchMenu();
}

void MainWindow::resumeAutoSwitch()
{
  if (!m_autoPaused) {
    return;
  }
  m_autoPaused = false;
  if (m_autoPauseTimer != nullptr) {
    m_autoPauseTimer->stop();
  }
  Settings::setValue(Settings::InputSwitch::Mode, Settings::InputSwitchAuto);
  Settings::save();
  if (m_coreProcess.isStarted()) {
    m_coreProcess.restart();
  }
  updateSwitchMenu();
}

void MainWindow::handleRoleSwap(const QString &role, const QString &data)
{
  if (!Settings::inputSwitchAvailable()) {
    qWarning("role swap: ignored, input switching is turned off in settings");
    return;
  }
  if (!m_roleSwapRole.isEmpty()) {
    qWarning("role swap: ignoring a request, a swap is already in progress");
    return;
  }

  if (role == QStringLiteral("client")) {
    // the other computer is taking over as server: connect to it
    qInfo().noquote() << "role swap: becoming a client of" << data;
    ui->lineHostname->setText(data);
    ui->rbModeClient->setChecked(true);
  } else if (role == QStringLiteral("server")) {
    qInfo("role swap: becoming the server");
    // The old server's layout is authoritative: it contains the current
    // positions and edge links of both screens. Always use the received copy,
    // even if our own (possibly stale) layout has the same computer names.
    const auto path = writeSwapConfig(data);
    if (path.isEmpty()) {
      // don't stop being a client: the server only gives up its role once we disconnect
      qWarning("role swap: no usable layout to become the server with, not swapping");
      return;
    }
    Settings::setValue(Settings::Server::ExternalConfig, true);
    Settings::setValue(Settings::Server::ExternalConfigFile, path);
    qInfo().noquote() << "role swap: using the layout received from the old server" << path;
    // the core takes the list of computers from the settings, not the layout file: a computer
    // that was only ever a client has none, so add every connected computer
    for (const auto &entry : std::as_const(m_computers)) {
      const auto name = entry.section('|', 0, 0);
      if (!name.isEmpty() && Settings::value(Settings::Computer::Name.arg(name)).toString().isEmpty()) {
        Settings::setValue(Settings::Computer::Name.arg(name), name);
        qInfo().noquote() << "role swap: added computer" << name;
      }
    }
    ui->rbModeServer->setChecked(true);
  } else {
    qWarning().noquote() << "role swap: unknown role" << role;
    return;
  }

  // the other computer is already trusted in its old role; trust it in the new one too,
  // or the swap would stop at a fingerprint prompt on each screen
  shareTrustAcrossRoles();

  saveSettings();
  // changing mode stops the core; start it again in the new role once it's down
  if (m_coreProcess.processState() != ProcessState::Stopped && m_coreProcess.processState() != ProcessState::Stopping)
    m_coreProcess.stop();
  startCoreWhenStopped();

  // if the two computers haven't found each other in the new roles by then, go back, so a
  // failed swap never leaves both computers waiting for a server
  m_roleSwapRole = role;
  if (m_roleSwapTimer == nullptr) {
    m_roleSwapTimer = new QTimer(this);
    m_roleSwapTimer->setSingleShot(true);
    connect(m_roleSwapTimer, &QTimer::timeout, this, &MainWindow::revertRoleSwap);
  }
  m_roleSwapTimer->start(45000);
}

QString MainWindow::writeSwapConfig(const QString &config)
{
  if (config.isEmpty())
    return {};

  // the settings folder can be read-only for the gui (e.g. ProgramData on Windows), so fall
  // back to folders the user can always write
  const QStringList folders = {
      Settings::settingsPath(), QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), QDir::tempPath()
  };
  for (const auto &folder : folders) {
    if (folder.isEmpty() || !QDir().mkpath(folder))
      continue;
    const auto path = QDir(folder).filePath(kSwapConfigName);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
      continue;
    const auto bytes = config.toUtf8();
    const bool written = file.write(bytes) == bytes.size();
    file.close();
    if (written && QFile(path).open(QIODevice::ReadOnly))
      return path;
    qWarning().noquote() << "role swap: couldn't write" << path;
  }
  return {};
}

void MainWindow::finishRoleSwap()
{
  if (m_roleSwapRole.isEmpty())
    return;
  qInfo().noquote() << "role swap: done, now the" << m_roleSwapRole;
  m_roleSwapRole.clear();
  m_roleSwapTimer->stop();
}

void MainWindow::revertRoleSwap()
{
  if (m_roleSwapRole.isEmpty())
    return;

  qWarning().noquote() << "role swap: the other computer didn't connect in time, going back to being the"
                       << (m_roleSwapRole == QStringLiteral("client") ? "server" : "client");
  // the old server's address is still in the hostname box, and the server keeps its layout
  if (m_roleSwapRole == QStringLiteral("client"))
    ui->rbModeServer->setChecked(true);
  else
    ui->rbModeClient->setChecked(true);
  m_roleSwapRole.clear();

  saveSettings();
  if (m_coreProcess.processState() != ProcessState::Stopped && m_coreProcess.processState() != ProcessState::Stopping)
    m_coreProcess.stop();
  startCoreWhenStopped();
}

void MainWindow::shareTrustAcrossRoles()
{
  FingerprintDatabase servers;
  FingerprintDatabase clients;
  servers.read(Settings::tlsTrustedServersDb());
  clients.read(Settings::tlsTrustedClientsDb());

  const auto trustedServers = servers.fingerprints();
  for (const auto &fingerprint : clients.fingerprints()) {
    servers.addTrusted(fingerprint);
  }
  for (const auto &fingerprint : trustedServers) {
    clients.addTrusted(fingerprint);
  }

  if (!servers.write(Settings::tlsTrustedServersDb()) || !clients.write(Settings::tlsTrustedClientsDb())) {
    qWarning("role swap: couldn't update the trusted fingerprints");
  }
}

void MainWindow::startCoreWhenStopped(int attempts)
{
  // A pending poll belongs to the role swap that scheduled it. A manual stop
  // or mode change bumps the generation, so it must not restart the core.
  const int generation = m_roleSwapStartGeneration;
  if (m_coreProcess.processState() == ProcessState::Stopped) {
    startCore();
    return;
  }
  if (attempts <= 0) {
    qWarning("role swap: the core didn't stop in time, not restarting it");
    return;
  }
  QTimer::singleShot(200, this, [this, attempts, generation] {
    if (generation == m_roleSwapStartGeneration)
      startCoreWhenStopped(attempts - 1);
  });
}

void MainWindow::setupActiveComputerBar()
{
  // a strip under the computer name: which computer has the cursor, plus a button per other
  // computer. the tray menu does the same, but the tray icon can be hidden (e.g. behind the
  // macOS menu bar notch).
  m_activeComputerBar = new QWidget(this);
  auto *layout = new QHBoxLayout(m_activeComputerBar);
  layout->setContentsMargins(3, 2, 3, 2);

  m_activeComputerIcon = new QLabel(m_activeComputerBar);
  m_activeComputerLabel = new QLabel(m_activeComputerBar);
  auto font = m_activeComputerLabel->font();
  font.setBold(true);
  m_activeComputerLabel->setFont(font);

  layout->addWidget(m_activeComputerIcon);
  layout->addWidget(m_activeComputerLabel);
  layout->addStretch();
  m_activeComputerButtons = new QHBoxLayout();
  layout->addLayout(m_activeComputerButtons);

  m_activeComputerBar->hide();
  if (auto *mainLayout = qobject_cast<QBoxLayout *>(centralWidget()->layout()); mainLayout != nullptr) {
    mainLayout->insertWidget(1, m_activeComputerBar);
  }
}

void MainWindow::updateActiveComputerBar()
{
  if (m_activeComputerBar == nullptr)
    return;

  const bool show = !m_activeComputer.isEmpty() && m_computers.size() >= 2;

  // clear the old buttons
  while (auto *item = m_activeComputerButtons->takeAt(0)) {
    if (auto *widget = item->widget())
      widget->deleteLater();
    delete item;
  }

  if (show) {
    auto describe = [](const QString &name, const QString &platform) {
      const auto label = platformLabel(platform);
      return label.isEmpty() ? name : QStringLiteral("%1 (%2)").arg(name, label);
    };

    for (const auto &entry : std::as_const(m_computers)) {
      const auto name = entry.section('|', 0, 0);
      const auto platform = entry.section('|', 1);
      if (name == m_activeComputer) {
        const auto ratio = devicePixelRatioF();
        auto pixmap = QPixmap::fromImage(
            drawActiveComputerIcon(platform, name, palette().color(QPalette::WindowText), static_cast<int>(18 * ratio))
        );
        pixmap.setDevicePixelRatio(ratio);
        m_activeComputerIcon->setPixmap(pixmap);
        m_activeComputerLabel->setText(QStringLiteral("Курсор сейчас на: %1").arg(describe(name, platform)));
        continue;
      }

      auto *button =
          new QPushButton(QStringLiteral("Перевести курсор на %1").arg(describe(name, platform)), m_activeComputerBar);
      connect(button, &QPushButton::clicked, this, [this, name] {
        qInfo().noquote() << "switch to computer requested from main window:" << name;
        m_coreProcess.requestSwitchToComputer(name);
      });
      m_activeComputerButtons->addWidget(button);
    }

    auto *macroButton = new QToolButton(m_activeComputerBar);
    macroButton->setObjectName(QStringLiteral("btnClickMacros"));
    macroButton->setText(QStringLiteral("Сценарии кликов"));
    macroButton->setPopupMode(QToolButton::InstantPopup);
    macroButton->setMenu(m_macroMenu);
    macroButton->setToolTip(QStringLiteral("Клики мышью на другом ПК по сценарию с возвратом курсора на прежнее место.")
    );
    m_activeComputerButtons->addWidget(macroButton);
  }

  // isHidden, not isVisible: the main window itself may be hidden in the tray
  if (m_activeComputerBar->isHidden() != show)
    return;

  m_activeComputerBar->setVisible(show);
  // the window has a fixed size while the log is collapsed, so grow or shrink it to fit
  if (!Settings::value(Settings::Gui::LogExpanded).toBool() && isVisible()) {
    setFixedSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    setMinimumSize(0, 0);
    adjustSize();
    setFixedSize(size());
  }
}

void MainWindow::setupInputSwitchBar()
{
  m_inputSwitchBar = new QWidget(this);
  auto *layout = new QHBoxLayout(m_inputSwitchBar);
  layout->setContentsMargins(3, 2, 3, 2);

  m_inputSwitchSettingsButton = new QPushButton(m_inputSwitchBar);
  m_inputSwitchSettingsButton->setObjectName(QStringLiteral("btnInputSwitchSettings"));
  m_inputSwitchSettingsButton->setToolTip(
      QStringLiteral("Открыть настройки быстрой смены сервера: выкл., вручную или автоматически.")
  );
  layout->addWidget(m_inputSwitchSettingsButton);
  layout->addStretch();

  m_roleSwitchButton = new QPushButton(m_inputSwitchBar);
  m_roleSwitchButton->setObjectName(QStringLiteral("btnRoleSwitch"));
  m_roleSwitchButton->setToolTip(QStringLiteral(
      "Сменить сервер: роли компьютеров поменяются, оба ядра перезапустятся. "
      "В отличие от «Перевести курсор на …», меняется тот ПК, к которому подключена мышь и клавиатура."
  ));
  m_roleSwitchButton->hide();
  layout->addWidget(m_roleSwitchButton);

  connect(m_inputSwitchSettingsButton, &QPushButton::clicked, this, &MainWindow::openInputSwitchSettings);
  connect(m_roleSwitchButton, &QPushButton::clicked, m_actionTakeControl, &QAction::trigger);

  if (auto *mainLayout = qobject_cast<QBoxLayout *>(centralWidget()->layout()); mainLayout != nullptr) {
    mainLayout->insertWidget(1, m_inputSwitchBar);
  }
  updateInputSwitchBar();
}

void MainWindow::updateInputSwitchBar()
{
  if (m_inputSwitchBar == nullptr || m_inputSwitchSettingsButton == nullptr || m_roleSwitchButton == nullptr) {
    return;
  }

  QString modeName;
  switch (Settings::inputSwitchMode()) {
  case Settings::InputSwitchManual:
    modeName = QStringLiteral("вручную");
    break;
  case Settings::InputSwitchAuto:
    modeName = QStringLiteral("автоматически");
    break;
  default:
    modeName = QStringLiteral("выключена");
    break;
  }
  m_inputSwitchSettingsButton->setText(QStringLiteral("Быстрая смена сервера: %1 — настроить…").arg(modeName));

  m_roleSwitchButton->setVisible(m_actionTakeControl->isVisible());
  m_roleSwitchButton->setEnabled(m_actionTakeControl->isEnabled());
  m_roleSwitchButton->setText(m_actionTakeControl->text());
}

void MainWindow::setupCursorLockBanner()
{
  m_cursorLockBanner = new QFrame(this);
  m_cursorLockBanner->setObjectName(QStringLiteral("cursorLockBanner"));
  m_cursorLockBanner->setStyleSheet(QStringLiteral(
      "QFrame#cursorLockBanner { background-color: #7a3f00; border: 2px solid #ffb74d; border-radius: 6px; }"
      "QLabel#cursorLockTitle { color: #ffffff; font-size: 14px; font-weight: 600; }"
      "QLabel#cursorLockHint { color: #ffe0b2; }"
  ));

  auto *layout = new QHBoxLayout(m_cursorLockBanner);
  layout->setContentsMargins(10, 6, 10, 6);
  layout->setSpacing(10);

  auto *iconLabel = new QLabel(m_cursorLockBanner);
  iconLabel->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxWarning).pixmap(28, 28));
  layout->addWidget(iconLabel);

  auto *textLayout = new QVBoxLayout();
  textLayout->setSpacing(1);
  auto *title = new QLabel(QStringLiteral("Переход курсора заблокирован: включён Scroll Lock"), m_cursorLockBanner);
  title->setObjectName(QStringLiteral("cursorLockTitle"));
  auto *hint = new QLabel(
      QStringLiteral("Нажмите Scroll Lock на клавиатуре, чтобы снова переходить между экранами."), m_cursorLockBanner
  );
  hint->setObjectName(QStringLiteral("cursorLockHint"));
  hint->setWordWrap(true);
  textLayout->addWidget(title);
  textLayout->addWidget(hint);
  layout->addLayout(textLayout, 1);

  m_cursorLockBanner->hide();
  if (auto *mainLayout = qobject_cast<QBoxLayout *>(centralWidget()->layout()); mainLayout != nullptr) {
    mainLayout->insertWidget(1, m_cursorLockBanner);
  }
}

void MainWindow::handleCursorLockChanged(bool locked)
{
  const bool wasLocked = m_cursorLocked;
  m_cursorLocked = locked;
  if (m_cursorLockBanner != nullptr) {
    m_cursorLockBanner->setVisible(locked);
  }
  if (!locked && m_cursorLockBubble != nullptr) {
    m_cursorLockBubble->hide();
  }
  if (locked && !wasLocked && m_trayIcon != nullptr) {
    m_trayIcon->showMessage(
        QStringLiteral("Переход курсора заблокирован"),
        QStringLiteral("Включён Scroll Lock. Нажмите Scroll Lock, чтобы снова переходить между экранами."),
        QSystemTrayIcon::Warning, 8000
    );
  }
  setTrayIcon();
  if (isVisible() && !Settings::value(Settings::Gui::LogExpanded).toBool()) {
    setFixedSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    setMinimumSize(0, 0);
    adjustSize();
    setFixedSize(size());
  }
}

void MainWindow::showCursorLockBubble()
{
  if (m_cursorLocked && m_cursorLockBubble != nullptr) {
    m_cursorLockBubble->popNearCursor();
  }
}

void MainWindow::showCursorArrivalEffect()
{
  if (m_cursorArrivalEffect != nullptr && Settings::value(Settings::InputSwitch::CursorTrail).toBool()) {
    const int seconds = qBound(1, Settings::value(Settings::InputSwitch::CursorTrailSeconds).toInt(), 10);
    m_cursorArrivalEffect->popAtCursor(seconds * 1000);
  }
}

bool MainWindow::setActiveComputerTrayIcon()
{
  if (m_activeComputer.isEmpty() || m_computers.size() < 2) {
    m_trayIcon->setToolTip(
        m_cursorLocked ? QStringLiteral("%1 — Scroll Lock: переход курсора заблокирован").arg(kAppName) : kAppName
    );
    return false;
  }

  QString platform;
  for (const auto &entry : std::as_const(m_computers)) {
    if (entry.section('|', 0, 0) == m_activeComputer)
      platform = entry.section('|', 1);
  }

  QColor color = Qt::black;
  if (deskflow::platform::isWindows()) {
    QSettings settings(
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
        QSettings::NativeFormat
    );
    const bool lightTaskbar = settings.value(QStringLiteral("SystemUsesLightTheme"), 0).toBool();
    color = lightTaskbar ? Qt::black : Qt::white;
  } else if (!deskflow::platform::isMac()) {
    color = isDarkMode() ? Qt::white : Qt::black;
  }

  QIcon icon;
  for (const int size : {16, 22, 32, 44, 64}) {
    icon.addPixmap(QPixmap::fromImage(drawActiveComputerIcon(platform, m_activeComputer, color, size)));
  }
  // on macOS a mask icon becomes a template image that follows the menu bar's light/dark look
  icon.setIsMask(deskflow::platform::isMac());
  m_trayIcon->setIcon(icon);

  const auto label = platformLabel(platform);
  QString tooltip =
      QStringLiteral("%1 — курсор сейчас на: %2")
          .arg(kAppName, label.isEmpty() ? m_activeComputer : QStringLiteral("%1 (%2)").arg(m_activeComputer, label));
  if (m_cursorLocked) {
    tooltip += QStringLiteral("\nScroll Lock: переход курсора заблокирован");
  }
  m_trayIcon->setToolTip(tooltip);
  return true;
}

void MainWindow::applyConfig()
{
  if (Settings::value(Settings::Gui::ShowVersionInTitle).toBool()) {
    setWindowTitle(QStringLiteral("%1 - %2").arg(kAppName, kDisplayVersion));
  } else {
    setWindowTitle(kAppName);
  }

  if (const auto host = Settings::value(Settings::Client::RemoteHost).toString(); !host.isEmpty())
    ui->lineHostname->setText(host);

  updateFingerprintButton();
  setTrayIcon();

  if (const auto ip = Settings::value(Settings::Core::Interface).toString(); !ip.isEmpty()) {
    m_serverStartIPs = {ip};
    m_serverStartSuggestedIP = ip;
  }

  coreModeToggled(true);
}

void MainWindow::saveSettings() const
{
  if (ui->rbModeClient->isChecked()) {
    Settings::setValue(Settings::Core::CoreMode, Settings::CoreMode::Client);
  } else if (ui->rbModeServer->isChecked()) {
    Settings::setValue(Settings::Core::CoreMode, Settings::CoreMode::Server);
  }
  if (!ui->lineHostname->text().isEmpty())
    Settings::setValue(Settings::Client::RemoteHost, ui->lineHostname->text());
  Settings::save();
}

void MainWindow::setTrayIcon()
{
  if (setActiveComputerTrayIcon())
    return;

  static const auto fallbackPath = QStringLiteral(":/icons/%1-%2/apps/64/%3");

  QString themeIcon = kRevFqdnName;
  if (!Settings::value(Settings::Gui::SymbolicTrayIcon).toBool()) {
    if (deskflow::platform::isMac())
      m_trayIcon->setIcon(QIcon::fromTheme(themeIcon));
    else
      m_trayIcon->setIcon(QIcon(fallbackPath.arg(kAppId, QStringLiteral("dark"), themeIcon)));
    return;
  }

  themeIcon.append(QStringLiteral("-symbolic"));

  if (deskflow::platform::isWindows()) {
    QSettings settings(
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
        QSettings::NativeFormat
    );
    const QString theme = settings.value(QStringLiteral("SystemUsesLightTheme"), 1).toBool() ? QStringLiteral("light")
                                                                                             : QStringLiteral("dark");
    m_trayIcon->setIcon(QIcon(fallbackPath.arg(kAppId, theme, themeIcon)));
    return;
  }

  auto icon = QIcon::fromTheme(themeIcon, QIcon(fallbackPath.arg(kAppId, iconMode(), themeIcon)));
  icon.setIsMask(true);
  m_trayIcon->setIcon(icon);
}

void MainWindow::handleLogLine(const QString &line)
{
  m_logDock->appendLine(line);
}

void MainWindow::handleUnrecognisedClient(const QString &clientName)
{
  if (m_ignoredClients.contains(clientName)) {
    qDebug("ignoring %s:", qPrintable(clientName));
    return;
  }

  if (m_newClientPromptShowing || m_serverConfigDialogVisible)
    return;

  if (Settings::value(Settings::Server::ExternalConfig).toBool())
    return;

  if (m_serverConfig.isFull() || m_serverConfig.computerExists(clientName))
    return;

  m_newClientPromptShowing = true;

  showAndActivate();

  if (deskflow::gui::messages::showNewClientPrompt(this, clientName)) {
    serverConnectionConfigureClient(clientName);
  } else {
    m_ignoredClients.insert(clientName);
  }

  m_newClientPromptShowing = false;
}

void MainWindow::handleConnectionRefused(deskflow::core::ConnectionRefusal reason)
{
  if (reason != deskflow::core::ConnectionRefusal::AlreadyConnected)
    return;

  if (!isVisible() || m_clientErrorVisible)
    return;

  m_clientErrorVisible = true;
  showAndActivate();

  const auto address = Settings::value(Settings::Client::RemoteHost).toString();
  QMessageBox::warning(
      this, tr("%1 Connection Error").arg(kAppName),
      tr("<p>Failed to connect to the server '%1'.</p>"
         "<p>A Client with your name is already connected to the server.</p>"
         "Please ensure that you're using a unique name and that only a "
         "single instance of the client process is running.</p>")
          .arg(address)
  );

  m_clientErrorVisible = false;
}

void MainWindow::handleMissingKeyboardLayouts(const QString &layouts)
{
  if (Settings::value(Settings::Gui::IgnoreMissingKeyboardLayouts).toBool())
    return;

  QMessageBox msgBox(this);
  msgBox.setIcon(QMessageBox::Warning);
  msgBox.setWindowTitle(tr("Missing Keyboard Layouts"));
  msgBox.setText(tr("<p>Keyboard layout support requires matching layouts on all computers. "
                    "The following layouts from the other computer are not installed on this computer:</p>"
                    "<p><b>%1</b></p>"
                    "<p>Please install them to enable support for these layouts.</p>")
                     .arg(layouts));

  auto *checkBox = new QCheckBox(tr("Don't show this again"), &msgBox);
  msgBox.setCheckBox(checkBox);
  msgBox.exec();

  if (checkBox->isChecked()) {
    Settings::setValue(Settings::Gui::IgnoreMissingKeyboardLayouts, true);
  }
}

void MainWindow::handlePeerFingerprint(const QString &fingerprint)
{
  const auto sha256Text = QString(fingerprint).remove(':');
  const Fingerprint sha256 = {QCryptographicHash::Sha256, QByteArray::fromHex(sha256Text.toLatin1())};

  const bool isClient = m_coreProcess.mode() == CoreMode::Client;
  if ((isClient && m_checkedServers.contains(sha256Text)) || (!isClient && m_checkedClients.contains(sha256Text))) {
    qDebug("ignoring fingerprint, already handled");
    return;
  }

  FingerprintDatabase db;
  db.read(trustedFingerprintDatabase());

  if (db.isTrusted(sha256)) {
    qDebug("fingerprint is trusted");
    return;
  }

  if (isClient) {
    m_checkedServers.append(sha256Text);
    m_coreProcess.stop();
  } else {
    m_checkedClients.append(sha256Text);
  }

  auto mode = isClient ? FingerprintDialogMode::Client : FingerprintDialogMode::Server;
  FingerprintDialog fingerprintDialog(this, m_fingerprint, mode, sha256);

  if (fingerprintDialog.exec() == QDialog::Accepted) {
    db.addTrusted(sha256);
    if (!db.write(trustedFingerprintDatabase())) {
      qCritical().noquote() << "unable to write fingerprint to db:" << trustedFingerprintDatabase();
      m_coreProcess.stop();
      return;
    }
    if (isClient) {
      m_checkedServers.removeAll(sha256Text);
      m_coreProcess.start();
    } else {
      m_checkedClients.removeAll(sha256Text);
    }
  }
}

void MainWindow::handleFileTransferStatus(const QString &json)
{
  m_fileTransferStatusJson = json;
  if (m_fileTransferCenter != nullptr) {
    m_fileTransferCenter->setStatusJson(json);
  }
  if (m_coreProcess.processState() == ProcessState::Started) {
    m_statusBar->setFileTransferStatus(json);
  }
}

void MainWindow::handleFileTransferJobs(const QString &json)
{
  m_fileTransferJobsJson = json;
  if (m_fileTransferCenter != nullptr) {
    m_fileTransferCenter->setJobsJson(json);
  }
}

void MainWindow::showFileTransferCenter()
{
  if (m_fileTransferCenter == nullptr) {
    m_fileTransferCenter = new FileTransferCenter(this);
    connect(m_fileTransferCenter, &FileTransferCenter::cancelJobRequested, this, [this](quint64 id) {
      m_coreProcess.sendFileTransferCommand(QStringLiteral("cancel"), QString::number(id));
    });
    connect(m_fileTransferCenter, &FileTransferCenter::openFolderRequested, this, [this](quint64 id) {
      m_coreProcess.sendFileTransferCommand(QStringLiteral("openFolder"), QString::number(id));
    });
    connect(m_fileTransferCenter, &FileTransferCenter::publishJobRequested, this, [this](quint64 id) {
      m_coreProcess.sendFileTransferCommand(QStringLiteral("publish"), QString::number(id));
    });
  }
  if (!m_fileTransferStatusJson.isEmpty()) {
    m_fileTransferCenter->setStatusJson(m_fileTransferStatusJson);
  }
  if (!m_fileTransferJobsJson.isEmpty()) {
    m_fileTransferCenter->setJobsJson(m_fileTransferJobsJson);
  }
  m_fileTransferCenter->show();
  m_fileTransferCenter->raise();
  m_fileTransferCenter->activateWindow();
}

bool MainWindow::maybeHideToTray()
{
  if (!Settings::value(Settings::Gui::CloseToTray).toBool()) {
    return false;
  }

  if (Settings::value(Settings::Gui::CloseReminder).toBool()) {
    messages::showCloseReminder(this);
    Settings::setValue(Settings::Gui::CloseReminder, false);
  }
  Settings::setValue(Settings::Gui::WindowGeometry, geometry());
  qDebug() << "hiding to tray";
  hide();
  return true;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
  if (event->spontaneous() && maybeHideToTray()) {
    event->ignore();
    return;
  }

  if (m_saveOnExit) {
    Settings::setValue(Settings::Gui::WindowGeometry, geometry());
    Settings::setValue(Settings::Gui::AutoStartCore, m_coreProcess.isStarted());
  }
  qDebug() << "quitting application";

  // any connected dock view acitons will be triggered
  // disconnect them before accepting the event
  disconnect(m_logDock->toggleViewAction(), &QAction::toggled, nullptr, nullptr);

  event->accept();
  QApplication::quit();
}

void MainWindow::showFirstConnectedMessage()
{
  if (Settings::value(Settings::Gui::ShownFirstConnectedMessage).toBool())
    return;
  Settings::setValue(Settings::Gui::ShownFirstConnectedMessage, true);
  messages::showFirstConnectedMessage(this);
}

void MainWindow::updateStatus()
{
  using enum ProcessState;
  const auto connection = m_coreProcess.connectionState();
  const auto process = m_coreProcess.processState();
  const bool isServer = (m_coreProcess.mode() == CoreMode::Server);
  if (process == Stopped || process == Started) {
    updateNetworkInfo();
    ui->btnEditName->setVisible(process == Stopped);
  }
  m_statusBar->setStatus(connection, process, isServer);
  m_statusBar->setFileTransferStatus(process == Started ? m_fileTransferStatusJson : QString());
}

void MainWindow::coreProcessStateChanged(ProcessState state)
{
  using enum ProcessState;
  updateStatus();
  if (state == Started) {
    qDebug() << "recording that core has started";
    Settings::setValue(Settings::Gui::AutoStartCore, true);
    if (m_coreProcess.mode() == CoreMode::Server &&
        !Settings::value(Settings::Gui::ShownServerFirstStartMessage).toBool()) {
      qDebug() << "starting core server for first time";
      messages::showFirstServerStartMessage(this);
      Settings::setValue(Settings::Gui::ShownServerFirstStartMessage, true);
    }
  }

  if (state == Started || state == Starting || state == RetryPending) {
    disconnect(ui->btnToggleCore, &QPushButton::clicked, m_actionStartCore, &QAction::trigger);
    connect(ui->btnToggleCore, &QPushButton::clicked, m_actionStopCore, &QAction::trigger, Qt::UniqueConnection);

    ui->btnRestartCore->setEnabled(true);
    m_actionStartCore->setVisible(false);
    m_actionRestartCore->setVisible(true);
    m_actionStopCore->setEnabled(true);

    if (state == Starting) {
      saveSettings();
    }

  } else {
    disconnect(ui->btnToggleCore, &QPushButton::clicked, m_actionStopCore, &QAction::trigger);
    connect(ui->btnToggleCore, &QPushButton::clicked, m_actionStartCore, &QAction::trigger, Qt::UniqueConnection);

    ui->btnRestartCore->setEnabled(false);
    m_actionStartCore->setVisible(true);
    m_actionRestartCore->setVisible(false);
    m_actionStopCore->setEnabled(false);
  }
  updateModeControlLabels();
}

void MainWindow::coreConnectionStateChanged(ConnectionState state)
{
  qDebug() << "core connection state changed:" << static_cast<int>(state);

  if (m_roleSwapRole == QStringLiteral("client") && state == ConnectionState::Connected)
    finishRoleSwap();

  updateStatus();

  // always assume connection is not secure when connection changes
  // to anything except connected. the only way the padlock shows is
  // when the correct TLS version string is detected.
  if (state != ConnectionState::Connected) {
    secureSocket(false);
  } else if (isVisible()) {
    showFirstConnectedMessage();
  }
}

void MainWindow::updateFingerprintButton()
{
  m_statusBar->setBtnFingerprintVisible(TlsUtility::isEnabled() && !m_fingerprint.data.isEmpty());
}

void MainWindow::hide()
{
#ifdef Q_OS_MACOS
  macOSNativeHide();
#else
  QMainWindow::hide();
#endif
  m_actionRestore->setVisible(true);
  m_actionMinimize->setVisible(false);
}

void MainWindow::changeEvent(QEvent *e)
{
  QMainWindow::changeEvent(e);
  if (e->type() == QEvent::PaletteChange) {
    updateIconTheme();
    setWindowIcon(QIcon::fromTheme(kRevFqdnName));
    setTrayIcon();
  } else if (e->type() == QEvent::LanguageChange) {
    ui->retranslateUi(this);
    updateModeControlLabels();
    updateNetworkInfo();
    updateStatus();
    serverClientsChanged({});
    updateText();
  }
}

bool MainWindow::eventFilter(QObject *obj, QEvent *event)
{
  if (obj != ui->lineEditName || event->type() != QEvent::KeyPress)
    return false;
  if (const auto keyEvent = static_cast<QKeyEvent *>(event); keyEvent->key() != Qt::Key_Escape)
    return false;
  ui->lineEditName->hide();
  ui->lblComputerName->show();
  ui->btnEditName->show();
  ui->lineEditName->setText(Settings::value(Settings::Core::ComputerName).toString());
  toggleCanRunCore(canRunCore());
  return true;
}

void MainWindow::updateText()
{
  m_menuFile->setTitle(tr("&File"));
  m_menuEdit->setTitle(tr("&Edit"));
  m_menuView->setTitle(tr("&View"));
  m_menuControl->setTitle(QStringLiteral("Управление"));
  m_menuHelp->setTitle(tr("&Help"));

  m_actionMinimize->setText(tr("&Minimize to tray"));
  m_actionQuit->setText(tr("&Quit"));
  m_actionTrayQuit->setText(tr("&Quit"));
  //: %1 will be the replaced with the appname
  m_actionRestore->setText(tr("&Open %1").arg(kAppName));
  m_actionSettings->setText(tr("&Preferences"));
  m_actionStartCore->setText(tr("&Start"));
  m_actionRestartCore->setText(tr("Rest&art"));
  m_actionStopCore->setText(tr("S&top"));
  //: %1 will be the replaced with the appname
  m_actionAbout->setText(tr("About %1...").arg(kAppName));
  m_actionCheckUpdates->setText(QStringLiteral("Проверить обновления…"));

  m_actionShowHelp->setText(tr("View &Help"));
  m_actionFileTransfers->setText(tr("File &transfers..."));
  m_actionInputSwitchSettings->setText(QStringLiteral("Быстрая смена сервера…"));

  //: start / restart core shortcut
  m_actionStartCore->setShortcut(QKeySequence(tr("Ctrl+S")));
  m_actionRestartCore->setShortcut(QKeySequence(tr("Ctrl+S")));

  //: stop core shortcut
  m_actionStopCore->setShortcut(QKeySequence(tr("Ctrl+T")));

  if (deskflow::platform::isWindows()) {
    //: Quit shortcut
    m_actionQuit->setShortcut(QKeySequence(tr("Ctrl+Q")));
    m_actionTrayQuit->setShortcut(QKeySequence(tr("Ctrl+Q")));
  }
}

void MainWindow::showConfigureServer(const QString &message)
{
  ServerConfigDialog dialog(this, serverConfig());
  dialog.message(message);
  if ((dialog.exec() == QDialog::Accepted) && m_coreProcess.isStarted()) {
    m_coreProcess.restart();
  }
}

void MainWindow::showConfigureClient()
{
  ClientConfigDialog dialog(this);
  if ((dialog.exec() == QDialog::Accepted) && m_coreProcess.isStarted()) {
    m_coreProcess.restart();
  }
}

void MainWindow::secureSocket(bool secureSocket)
{
  m_secureSocket = secureSocket;
  updateSecurityIcon(m_statusBar->securityIconVisible());
}

void MainWindow::updateComputerName()
{
  const auto computerName = Settings::value(Settings::Core::ComputerName).toString();
  ui->lblComputerName->setText(computerName);
  ui->lineEditName->setText(computerName);
  m_serverConfig.updateServerName();
}

void MainWindow::showAndActivate()
{
  const auto wasVisible = isVisible();
#ifdef Q_OS_MACOS
  forceAppActive();
#endif
  showNormal();
  raise();
  activateWindow();
  m_actionRestore->setVisible(false);
  m_actionMinimize->setVisible(true);
  if (!wasVisible)
    restoreWindow();
}

void MainWindow::showHostNameEditor()
{
  ui->lineEditName->show();
  ui->lblComputerName->hide();
  ui->btnEditName->hide();
  toggleCanRunCore(false);
  ui->lineEditName->setFocus();
}

void MainWindow::setHostName()
{
  ui->lineEditName->hide();
  ui->lblComputerName->show();
  ui->btnEditName->show();
  toggleCanRunCore(canRunCore());

  QString text = ui->lineEditName->text();
  const auto computerName = Settings::value(Settings::Core::ComputerName).toString();

  if (text == computerName)
    return;

  const bool isServer = ui->rbModeServer->isChecked();
  bool existingComputer = false;
  if (isServer)
    existingComputer = serverConfig().computerExists(text);

  if (!ui->lineEditName->hasAcceptableInput() || text.isEmpty() || existingComputer) {
    blockSignals(true);
    ui->lineEditName->setText(computerName);
    blockSignals(false);

    const auto title = tr("Invalid Computer Name");
    QString body;
    if (existingComputer) {
      body = tr("Computer name already exists");
    } else {
      body =
          tr("The name you have chosen is invalid.\n\n"
             "Valid names:\n"
             "• Use letters and numbers\n"
             "• May also use _ or -\n"
             "• Are between 1 and 255 characters");
    }
    QMessageBox::information(this, title, body);
    return;
  }

  ui->lblComputerName->setText(ui->lineEditName->text());
  Settings::setValue(Settings::Core::ComputerName, ui->lineEditName->text());
  if (isServer)
    serverConfig().updateServerName();
  applyConfig();
}

QString MainWindow::trustedFingerprintDatabase() const
{
  const bool isClient = m_coreProcess.mode() == CoreMode::Client;
  return isClient ? Settings::tlsTrustedServersDb() : Settings::tlsTrustedClientsDb();
}

bool MainWindow::generateCertificate()
{
  const auto certificate = Settings::value(Settings::Security::Certificate).toString();
  if (!QFile::exists(certificate) && !TlsUtility::generateCertificate()) {
    return false;
  }

  m_fingerprint = {QCryptographicHash::Sha256, TlsUtility::certFingerprint()};
  updateFingerprintButton();
  return true;
}

void MainWindow::serverClientsChanged(const QStringList &clients)
{
  if (m_coreProcess.mode() != CoreMode::Server || !m_coreProcess.isStarted())
    return;
  m_statusBar->setServerClients(clients);
}

void MainWindow::daemonIpcClientConnectionFailed()
{
  if (deskflow::gui::messages::showDaemonOffline(this)) {
    m_coreProcess.retryDaemon();
  }
}

void MainWindow::toggleCanRunCore(bool enableButtons)
{
  const bool isStarted = m_coreProcess.isStarted();
  ui->btnToggleCore->setEnabled(enableButtons);
  ui->btnRestartCore->setEnabled(enableButtons && isStarted);
  m_actionStartCore->setEnabled(enableButtons);
  m_actionStopCore->setEnabled(enableButtons && isStarted);
}

void MainWindow::remoteHostChanged(const QString &newRemoteHost)
{
  m_coreProcess.setAddress(newRemoteHost);
  toggleCanRunCore(!newRemoteHost.isEmpty() && ui->rbModeClient->isChecked());
  if (newRemoteHost.isEmpty()) {
    Settings::setValue(Settings::Client::RemoteHost);
  } else {
    Settings::setValue(Settings::Client::RemoteHost, newRemoteHost);
  }
}

void MainWindow::updateIpLabel(const QStringList &addresses)
{
  const auto mode = m_coreProcess.mode();
  if (mode == CoreMode::None) {
    return;
  }

  static const auto colorText = QStringLiteral(R"(<span style="color:%1;">%2</span>)");
  const bool serverStarted = m_coreProcess.isStarted();
  const bool fixedIP = !Settings::value(Settings::Core::Interface).toString().isEmpty();

  if (!fixedIP && addresses.isEmpty() && !serverStarted || (serverStarted && m_serverStartSuggestedIP.isEmpty())) {
    ui->lblIpAddresses->setText(colorText.arg(palette().linkVisited().color().name(), tr("No IP Detected")));
    ui->lblIpAddresses->setToolTip(tr("Unable to detect an IP address. Check your network connection is active."));
    return;
  }

  QString labelText = fixedIP ? tr("Using IP: ") : tr("Suggested IP: ");
  QString toolTipText = tr("<p>If connecting via the hostname fails, try %1</p>");

  const bool filterIpList = (serverStarted || fixedIP);
  const QRegularExpression ipListFilter(filterIpList ? QStringLiteral("(%1)").arg(m_serverStartIPs.join("|")) : "");
  const QStringList ipList = addresses.filter(ipListFilter);

  bool IPValid = true;
  if (filterIpList && (m_serverStartSuggestedIP != m_currentIpAddress) || !ipList.contains(m_serverStartSuggestedIP)) {
    IPValid = !ipList.isEmpty();
  }

  if (IPValid) {
    m_currentIpAddress = ipList.first();
    labelText.append(m_currentIpAddress);
  } else {
    labelText.append(colorText.arg(palette().linkVisited().color().name(), m_serverStartSuggestedIP));
    toolTipText.append(tr("\nA bound IP is now invalid, you may need to restart the server."));
  }

  if (ipList.count() < 2 || fixedIP) {
    toolTipText = toolTipText.arg(tr("the suggested IP."));
  } else {
    toolTipText = toolTipText.arg(tr("one of the following IPs:<br/>%1").arg(ipList.join("<br/>")));
  }

  ui->lblIpAddresses->setText(labelText);
  ui->lblIpAddresses->setToolTip(mode == CoreMode::Server ? toolTipText : QString());
}

void MainWindow::updateTimeoutDelay(int newDelay)
{
  m_statusBar->setConnectionInterval(newDelay);
}

void MainWindow::setHelpFilePath()
{
  const QString appPath = QCoreApplication::applicationDirPath();
  auto buildPath = QString("%1/../docs/HelpMain.md").arg(appPath);
  auto installPath = QString("%1/../share/doc/%2/HelpMain.md").arg(appPath, kAppId);
  if (deskflow::platform::isMac()) {
    installPath = QString("%1/../Resources/docs/HelpMain.md").arg(appPath);
    buildPath = QString("%1/../../../../docs/HelpMain.md").arg(appPath);
  } else if (deskflow::platform::isWindows()) {
    installPath = QString("%1/docs/HelpMain.md").arg(appPath);
  }

  buildPath = QDir::cleanPath(buildPath);
  installPath = QDir::cleanPath(installPath);

  if (QFile::exists(installPath))
    m_helpPath = QUrl::fromLocalFile(installPath);
  else if (QFile::exists(buildPath))
    m_helpPath = QUrl::fromLocalFile(buildPath);
  else
    m_helpPath = kUrlWiki;
}

void MainWindow::showHelpViewer() const
{
  if (m_helpPath.isLocalFile()) {
    HelpDialog dialogHelp(this->centralWidget(), m_helpPath);
    dialogHelp.exec();
  } else {
    QDesktopServices::openUrl(m_helpPath);
  }
}

bool MainWindow::canRunCore() const
{
  const auto mode = m_coreProcess.mode();
  const bool isServer = mode == Settings::CoreMode::Server;
  const bool isClient = mode == Settings::CoreMode::Client;
  return ((isServer || isClient) && (isClient && !ui->lineHostname->text().isEmpty()) || isServer);
}
