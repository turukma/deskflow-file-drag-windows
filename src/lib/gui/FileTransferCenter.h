/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QDialog>
#include <QJsonObject>
#include <QString>
#include <QVector>

class QLabel;
class QPushButton;
class QTableWidget;

//! Non-modal status and transfer center window.
//!
//! It is a pure presenter: the core owns the peers and jobs and sends compact JSON
//! snapshots through IPC. No paths or file handles are read here.
class FileTransferCenter : public QDialog
{
  Q_OBJECT

public:
  explicit FileTransferCenter(QWidget *parent = nullptr);

  //! JSON without the base64 line-IPC envelope, decoded by CoreProcess.
  void setStatusJson(const QString &json);
  void setJobsJson(const QString &json);

  //! Plain text put on the clipboard by "Copy diagnostics". Contains no file paths.
  QString diagnosticText() const;

  //! True when the latest status snapshot says that a peer still runs pre-1.9 Deskflow.
  bool hasLegacyPeer() const;

Q_SIGNALS:
  void cancelJobRequested(quint64 jobId);
  void openFolderRequested(quint64 jobId);
  void publishJobRequested(quint64 jobId);

private Q_SLOTS:
  void copyDiagnostics();

private:
  void rebuildPeerTable();
  void rebuildJobTable();

  QLabel *m_summary = nullptr;
  QLabel *m_hint = nullptr;
  QTableWidget *m_peers = nullptr;
  QTableWidget *m_jobs = nullptr;
  QLabel *m_jobsEmpty = nullptr;
  QPushButton *m_copyDiagnostics = nullptr;
  QJsonObject m_status;
  QJsonObject m_jobsSnapshot;
};
