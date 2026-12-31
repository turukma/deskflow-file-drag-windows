/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2024 - 2026 Chris Rizzitello <sithord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 - 2024 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2008 Volker Lanz <vl@fidra.de>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QMainWindow>
#include <QProcess>
#include <QRegularExpression>
#include <QSystemTrayIcon>
#include <QUrl>

#include "UpdateManager.h"
#include "common/MonitorLayout.h"
#include "config/ServerConfig.h"
#include "gui/core/CoreProcess.h"
#include "gui/core/NetworkMonitor.h"
#include "net/Fingerprint.h"

#ifdef Q_OS_MACOS
#include "gui/OSXHelpers.h"
#endif

class QAction;
class QHBoxLayout;
class QLabel;
class QTimer;
class QMenu;
class QLocalServer;
class QPushButton;
class QFrame;
class ScrollLockBubble;
class CursorArrivalEffect;

class DeskflowApplication;
class FileTransferCenter;
class LogDock;
class StatusBar;

namespace Ui {
class MainWindow;
}

namespace deskflow::gui::ipc {
class DaemonIpcClient;
}

class MainWindow : public QMainWindow
{
  using ConnectionState = deskflow::core::ConnectionState;
  using CoreMode = Settings::CoreMode;
  using CoreProcess = deskflow::gui::CoreProcess;
  using NetworkMonitor = deskflow::gui::NetworkMonitor;
  using ProcessState = deskflow::core::ProcessState;

  Q_OBJECT

public:
  enum class LogLevel
  {
    Error,
    Info
  };

public:
  explicit MainWindow();
  ~MainWindow() override;

  [[nodiscard]] CoreMode coreMode() const
  {
    return m_coreProcess.mode();
  }
  void open();
  ServerConfig &serverConfig()
  {
    return m_serverConfig;
  }

  void hide();

protected:
  void changeEvent(QEvent *e) override;
  bool eventFilter(QObject *obj, QEvent *event) override;

private:
  /**
   * @brief updateText Update all text not in the UI
   */
  void updateText();
  void toggleLogVisible(bool visible);

  void settingsChanged(const QString &key = QString());
  void serverConfigSaving();
  void coreProcessError(CoreProcess::Error error);
  void coreConnectionStateChanged(ConnectionState state);
  void coreProcessStateChanged(ProcessState state);

  void trayIconActivated(QSystemTrayIcon::ActivationReason reason);
  void serverConnectionConfigureClient(const QString &clientName);

  void clearSettings();
  void openAboutDialog();
  void openUpdateDialog(bool checkFirst);
  void checkForGitHubUpdates();
  void openSettings();
  void openInputSwitchSettings();
  void openSettingsTab(int tabIndex);
  void startCore();
  void stopCore();
  bool saveServerConfig();
  void resetCore();

  void showMyFingerprint();
  void updateSecurityIcon(bool visible);
  void updateNetworkInfo();

  void coreModeToggled(bool checked);
  void updateModeControls();
  void updateModeControlLabels();
  std::unique_ptr<Ui::MainWindow> ui;

  void createMenuBar();
  void setupTrayIcon();
  void applyConfig();
  void setTrayIcon();
  void handleActiveComputerChanged(const QString &active, const QStringList &computers);
  void handleMonitorLayouts(const QString &json);
  void updateSwitchMenu();
  void updateMacroMenu();
  void openClickMacros();
  void setupActiveComputerBar();
  void setupInputSwitchBar();
  void updateInputSwitchBar();
  void setupCursorLockBanner();
  void handleCursorLockChanged(bool locked);
  void showCursorLockBubble();
  void showCursorArrivalEffect();
  void handleRoleSwap(const QString &role, const QString &data);
  void pauseAutoSwitch();
  void resumeAutoSwitch();
  void finishRoleSwap();
  void revertRoleSwap();
  static void shareTrustAcrossRoles();
  static QString writeSwapConfig(const QString &config);
  inline static const auto kSwapConfigName = QStringLiteral("deskflow-server-swap.conf");
  void startCoreWhenStopped(int attempts = 50);
  void updateActiveComputerBar();
  bool setActiveComputerTrayIcon();
  void handleUnrecognisedClient(const QString &clientName);
  void handleConnectionRefused(deskflow::core::ConnectionRefusal reason);
  void handlePeerFingerprint(const QString &fingerprint);
  void handleMissingKeyboardLayouts(const QString &layouts);
  void handleFileTransferStatus(const QString &json);
  void handleFileTransferJobs(const QString &json);
  void showFileTransferCenter();
  void closeEvent(QCloseEvent *event) override;
  bool maybeHideToTray();
  void secureSocket(bool secureSocket);
  void connectSlots();
  void handleLogLine(const QString &line);
  void updateFingerprintButton();
  void updateComputerName();
  void saveSettings() const;
  void showConfigureServer(const QString &message);
  void showConfigureClient();
  void restoreWindow();
  void setupControls();
  void showFirstConnectedMessage();
  void updateStatus();
  void showAndActivate();
  void showHostNameEditor();
  void setHostName();
  void daemonIpcClientConnectionFailed();
  void toggleCanRunCore(bool enableButtons);
  void remoteHostChanged(const QString &newRemoteHost);
  void updateIpLabel(const QStringList &addresses);
  void updateTimeoutDelay(int newDelay);
  void setHelpFilePath();
  void showHelpViewer() const;

  bool canRunCore() const;

  /**
   * @brief trustedFingerprintDatabase get the FingerprintDatabase for the trusted clients or trusted servers.
   * @return The path to the trusted fingerprint file
   */
  QString trustedFingerprintDatabase() const;

  /**
   * @brief generateCertificate Generate a new certificate
   * @return true when successful
   */
  bool generateCertificate();

  Fingerprint m_fingerprint;

  void serverClientsChanged(const QStringList &clients);

  inline static const auto m_guiSocketName = QStringLiteral("deskflow-gui");
  inline static const auto m_nameRegEx = QRegularExpression(QStringLiteral("^[\\w\\-_\\.]{0,255}$"));

  UpdateManager m_updateManager;
  bool m_secureSocket = false;
  bool m_saveOnExit = true;
  bool m_clientErrorVisible = false;
  ServerConfig m_serverConfig;
  deskflow::gui::CoreProcess m_coreProcess;
  QSet<QString> m_ignoredClients;
  bool m_newClientPromptShowing = false;
  bool m_serverConfigDialogVisible = false;
  QSize m_expandedSize = QSize();
  QStringList m_checkedClients;
  QStringList m_checkedServers;
  QSystemTrayIcon *m_trayIcon = nullptr;
  QMenu *m_trayMenu = nullptr;
  QString m_activeComputer;
  QStringList m_computers; // "name|platform"
  QList<deskflow::cursors::ComputerMonitors> m_monitorLayouts;
  QList<QAction *> m_switchActions;
  QTimer *m_roleSwapTimer = nullptr;
  QTimer *m_autoPauseTimer = nullptr;
  int m_roleSwapStartGeneration = 0;
  bool m_autoPaused = false;
  QString m_roleSwapRole; // the role a swap in progress is changing to, empty if none
  QWidget *m_activeComputerBar = nullptr;
  QLabel *m_activeComputerIcon = nullptr;
  QLabel *m_activeComputerLabel = nullptr;
  QHBoxLayout *m_activeComputerButtons = nullptr;
  QWidget *m_inputSwitchBar = nullptr;
  QPushButton *m_inputSwitchSettingsButton = nullptr;
  QPushButton *m_roleSwitchButton = nullptr;
  QFrame *m_cursorLockBanner = nullptr;
  bool m_cursorLocked = false;
  ScrollLockBubble *m_cursorLockBubble = nullptr;
  CursorArrivalEffect *m_cursorArrivalEffect = nullptr;
  QLocalServer *m_guiDupeChecker = nullptr;
  deskflow::gui::ipc::DaemonIpcClient *m_daemonIpcClient = nullptr;

  LogDock *m_logDock;
  StatusBar *m_statusBar = nullptr;

  // Window Menu
  QMenu *m_menuFile = nullptr;
  QMenu *m_menuEdit = nullptr;
  QMenu *m_menuView = nullptr;
  QMenu *m_menuControl = nullptr;
  QMenu *m_macroMenu = nullptr;
  QMenu *m_menuHelp = nullptr;

  // Window Actions
  QAction *m_actionAbout = nullptr;
  QAction *m_actionCheckUpdates = nullptr;
  QAction *m_actionMinimize = nullptr;
  QAction *m_actionQuit = nullptr;
  QAction *m_actionTrayQuit = nullptr;
  QAction *m_actionRestore = nullptr;
  QAction *m_actionSettings = nullptr;
  QAction *m_actionStartCore = nullptr;
  QAction *m_actionRestartCore = nullptr;
  QAction *m_actionStopCore = nullptr;
  QAction *m_actionShowHelp = nullptr;
  QAction *m_actionFileTransfers = nullptr;
  QAction *m_actionTakeControl = nullptr;
  QAction *m_actionPauseAuto = nullptr;
  QAction *m_actionInputSwitchSettings = nullptr;

  // Network monitoring
  NetworkMonitor *m_networkMonitor = nullptr;
  QString m_currentIpAddress;

  // File transfer status and Transfer Center (the core owns the actual state)
  FileTransferCenter *m_fileTransferCenter = nullptr;
  QString m_fileTransferStatusJson;
  QString m_fileTransferJobsJson;

  // Server IP strategy optimization
  QStringList m_serverStartIPs;
  QString m_serverStartSuggestedIP;
  QUrl m_helpPath;
};
