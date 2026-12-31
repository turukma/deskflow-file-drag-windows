/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Two-Way contributors
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QObject>
#include <QPointer>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;
class QProcess;
class QFile;

//! Finds, downloads and prepares the latest portable GitHub release.
class UpdateManager : public QObject
{
  Q_OBJECT
public:
  enum class State
  {
    Idle,
    Checking,
    UpToDate,
    CheckFailed,
    Available,
    Downloading,
    Verifying,
    Extracting,
    ReadyToInstall,
    DownloadFailed
  };
  Q_ENUM(State)

  struct Release
  {
    QString version;
    QString tagName;
    QString title;
    QString htmlUrl;
    QString portableAssetName;
    QUrl portableUrl;
    QUrl checksumsUrl;
    qint64 portableSize = 0;
  };

  //! currentVersion exists so tests can simulate an older installed build.
  explicit UpdateManager(QObject *parent = nullptr, const QString &currentVersion = QString());

  State state() const
  {
    return m_state;
  }
  bool isBusy() const;
  bool isReadyToInstall() const
  {
    return m_state == State::ReadyToInstall;
  }
  QString errorString() const
  {
    return m_error;
  }
  const Release &release() const
  {
    return m_release;
  }
  QString readyExecutable() const
  {
    return m_readyExecutable;
  }
  QString readyDirectory() const
  {
    return m_readyDirectory;
  }
  QString currentVersion() const
  {
    return m_currentVersion;
  }

  //! Ask GitHub for the latest published release. Repeated calls are ignored while busy.
  void checkForUpdates();
  //! Download and verify the portable ZIP, then extract it next to the current installation.
  void startDownload();
  //! Start a hidden PowerShell helper that waits for this process (and its old core) to exit,
  //! then launches the freshly extracted deskflow.exe.
  bool launchRestartHelper(QString *errorString = nullptr);

  static QString versionFromTag(const QString &tagName);
  static bool isNewerVersion(const QString &candidate, const QString &current);
  //! Pick the portable ZIP and SHA256SUMS.txt from a GitHub "latest release" JSON document.
  static bool parseLatestRelease(const QByteArray &json, Release *release, QString *errorString = nullptr);
  //! Return the SHA-256 hex digest for fileName from a GNU/BSD sha256sums-style file.
  static QString checksumForFile(const QString &sumsText, const QString &fileName);
  static QString restartHelperScript();

Q_SIGNALS:
  void stateChanged();
  void updateAvailable(const QString &version);
  void downloadProgress(qint64 received, qint64 total);

private:
  void setState(State state, const QString &errorString = QString());
  void finishCheck(QNetworkReply *reply);
  void startHtmlFallbackCheck(const QString &apiError);
  void finishHtmlFallbackCheck(QNetworkReply *reply);
  void applyLatestRelease(const Release &release);
  void failDownload(const QString &errorString);
  void finishChecksumRequest(QNetworkReply *reply);
  void startArchiveDownload();
  void finishArchiveDownload(QNetworkReply *reply);
  bool verifyArchive(QString *errorString) const;
  void startExtraction();
  void finishExtraction(int exitCode, int exitStatus);
  QString extractRoot() const;
  void removeOwnedDirectory(const QString &path);

  QNetworkAccessManager *m_network = nullptr;
  QPointer<QNetworkReply> m_checkReply;
  QPointer<QNetworkReply> m_checksumReply;
  QPointer<QNetworkReply> m_downloadReply;
  QProcess *m_extractProcess = nullptr;
  QFile *m_downloadFile = nullptr;
  State m_state = State::Idle;
  QString m_error;
  Release m_release;
  QString m_expectedChecksum;
  QString m_expectedChecksumText;
  QString m_workDir;
  QString m_zipPath;
  QString m_readyDirectory;
  QString m_readyExecutable;
  QByteArray m_checksumData;
  QString m_currentVersion;
  QString m_fallbackReason;
};
