/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Two-Way contributors
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QDialog>

class QLabel;
class QProgressBar;
class QPushButton;
class UpdateManager;

class UpdateDialog : public QDialog
{
  Q_OBJECT
public:
  explicit UpdateDialog(UpdateManager *manager, QWidget *parent = nullptr);

Q_SIGNALS:
  void restartRequested();

public Q_SLOTS:
  void reject() override;

private:
  void refresh();
  void primaryClicked();
  void openReleasePage();

  UpdateManager *m_manager = nullptr;
  QLabel *m_heading = nullptr;
  QLabel *m_details = nullptr;
  QLabel *m_progressText = nullptr;
  QProgressBar *m_progress = nullptr;
  QPushButton *m_releaseLink = nullptr;
  QPushButton *m_close = nullptr;
  QPushButton *m_primary = nullptr;
  int m_renderedState = -1;
  qint64 m_progressReceived = 0;
  qint64 m_progressTotal = 0;
};
