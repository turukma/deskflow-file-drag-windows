/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2012 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2008 Volker Lanz <vl@fidra.de>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once
#include <QDialog>

#include "common/MonitorLayout.h"
#include "gui/config/ServerConfig.h"

class SettingsDialogButtonBox;
class QCheckBox;
class QComboBox;
class QLabel;
class QSpinBox;
class QWidget;

namespace Ui {
class SettingsDialog;
}

class SettingsDialog : public QDialog
{
  Q_OBJECT

public:
  void extracted();
  SettingsDialog(
      QWidget *parent, const ServerConfig &serverConfig, int startTab = 0,
      const QList<deskflow::cursors::ComputerMonitors> &monitorLayouts = {}
  );
  ~SettingsDialog() override;

Q_SIGNALS:
  void requestRemoveAllSettings();

protected:
  void changeEvent(QEvent *e) override;

private:
  void initConnections();
  void regenCertificates();
  void browseCertificatePath();
  void browseLogPath();
  void setLogToFile(bool logToFile);
  void accept() override;
  bool isClientMode() const;
  void updateTlsControls();
  void updateTlsControlsEnabled();
  void resetAllSettings();
  void updateText();

  /// @brief Load all settings.
  void loadFromConfig();

  /// @brief Updates the key length value based on the loaded file.
  void updateKeyLengthOnFile(const QString &path);

  /// @brief Enables controls when they should be.
  void updateControls();
  void updateArrivalControls() const;
  deskflow::cursors::ArrivalPoint arrivalPointFromUi() const;
  void loadArrivalPoint(const deskflow::cursors::ArrivalPoint &point);
  void storeArrivalPoint();
  void loadArrivalTargets();
  void showArrivalTarget(const QString &name);

  /// @brief updates the setting vaule for key size.
  void updateRequestedKeySize() const;

  /// @brief update if the log level warning is shown
  void logLevelChanged();

  /**
   * @brief isModified
   * @return true when any client settings in the gui do not match the stored settings values.
   */
  bool isModified() const;

  /**
   * @brief isDefault
   * @return true if all client settings match the default values
   */
  bool isDefault() const;

  /**
   * @brief Set the gui values to the defalut values for all client settings
   */
  void resetToDefault();

  /**
   * @brief setButtonBoxEnabledButtons
   * Enable / Disable the button box buttons based on the state of the gui
   */
  void setButtonBoxEnabledButtons() const;

  bool m_interfaceSetOnLoad = false;
  QList<deskflow::cursors::ComputerMonitors> m_monitorLayouts;
  QMap<QString, deskflow::cursors::ArrivalPoint> m_arrivalPoints;
  QMap<QString, deskflow::cursors::ArrivalPoint> m_arrivalPointsOriginal;
  QMap<QString, deskflow::cursors::ArrivalPoint> m_arrivalDefaults;
  QString m_arrivalTargetName;
  bool m_updatingArrival = false;
  QComboBox *m_inputSwitchMode = nullptr;
  QCheckBox *m_cursorTrailCheck = nullptr;
  QSpinBox *m_cursorTrailSeconds = nullptr;
  QWidget *m_arrivalControls = nullptr;
  QLabel *m_arrivalUnavailable = nullptr;
  QComboBox *m_arrivalTarget = nullptr;
  QComboBox *m_arrivalMonitor = nullptr;
  QComboBox *m_arrivalPlace = nullptr;
  QSpinBox *m_arrivalX = nullptr;
  QSpinBox *m_arrivalY = nullptr;
  QWidget *m_arrivalCustomRow = nullptr;
  std::unique_ptr<Ui::SettingsDialog> ui;
  const ServerConfig &m_serverConfig;
  SettingsDialogButtonBox *m_buttonBox = nullptr;
};
