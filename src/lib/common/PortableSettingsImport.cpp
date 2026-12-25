/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "PortableSettingsImport.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>

namespace deskflow {

namespace {

constexpr auto kCoreModeKey = "core/coreMode";

QString absoluteClean(const QString &path)
{
  return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

bool copyOverwrite(const QString &source, const QString &destination)
{
  if (!QFileInfo::exists(source)) {
    return false;
  }
  if (!QDir().mkpath(QFileInfo(destination).absolutePath())) {
    return false;
  }
  if (QFileInfo::exists(destination) && !QFile::remove(destination)) {
    return false;
  }
  return QFile::copy(source, destination);
}

bool copyTlsDirectory(const QString &oldSettingsDir, const QString &newSettingsDir)
{
  const QDir source(QDir(oldSettingsDir).filePath(QStringLiteral("tls")));
  if (!source.exists()) {
    return true; // no certificate was stored in the old portable folder
  }
  QDirIterator iterator(source.absolutePath(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
  while (iterator.hasNext()) {
    const QString from = iterator.next();
    const QString to =
        QDir(QDir(newSettingsDir).filePath(QStringLiteral("tls"))).filePath(source.relativeFilePath(from));
    if (!copyOverwrite(from, to)) {
      return false;
    }
  }
  return true;
}

QString relocatedPath(const QString &value, const QString &oldRoot, const QString &newRoot)
{
  if (value.isEmpty() || !QFileInfo(value).isAbsolute()) {
    return {};
  }
  const QString relative = QDir(oldRoot).relativeFilePath(QFileInfo(value).absoluteFilePath());
  if (relative.isEmpty() || relative == QStringLiteral("..") || relative.startsWith(QStringLiteral("../")) ||
      QDir::isAbsolutePath(relative)) {
    return {};
  }
  return QDir::cleanPath(QDir(newRoot).filePath(relative));
}

void rewriteImportedPaths(const QString &settingsFile, const QString &oldSettingsDir, const QString &newSettingsDir)
{
  const QString oldRoot = QFileInfo(oldSettingsDir).absolutePath();
  const QString newRoot = QFileInfo(newSettingsDir).absolutePath();
  QSettings imported(settingsFile, QSettings::IniFormat);
  for (const auto &key : {QStringLiteral("security/certificate"), QStringLiteral("log/file")}) {
    const auto value = imported.value(key).toString();
    const auto moved = relocatedPath(value, oldRoot, newRoot);
    if (!moved.isEmpty()) {
      imported.setValue(key, moved);
    }
  }
  const auto certificateKey = QStringLiteral("security/certificate");
  const auto certificate = imported.value(certificateKey).toString();
  if (!certificate.isEmpty() && !QFileInfo::exists(certificate)) {
    const auto localCertificate =
        QDir(QDir(newSettingsDir).filePath(QStringLiteral("tls"))).filePath(QFileInfo(certificate).fileName());
    if (QFileInfo::exists(localCertificate)) {
      imported.setValue(certificateKey, localCertificate);
    }
  }
  // Only point to a relocated external layout when the file was actually
  // copied. A custom layout with another name stays at its still-working
  // original location instead of becoming a nonexistent path.
  const auto externalKey = QStringLiteral("server/externalConfigFile");
  const auto external = imported.value(externalKey).toString();
  const auto movedExternal = relocatedPath(external, oldRoot, newRoot);
  if (!movedExternal.isEmpty() && QFileInfo::exists(movedExternal)) {
    imported.setValue(externalKey, movedExternal);
  }
  imported.sync();
}

QStringList candidateFolders(const QStringList &roots)
{
  QStringList result;
  QSet<QString> seen;
  auto add = [&](const QString &path) {
    if (path.isEmpty()) {
      return;
    }
    const QString clean = absoluteClean(path);
    if (!QFileInfo(clean).isDir() || seen.contains(clean)) {
      return;
    }
    seen.insert(clean);
    result.append(clean);
  };
  for (const QString &root : roots) {
    add(root);
    const QFileInfoList children =
        QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &child : children) {
      add(child.absoluteFilePath());
    }
  }
  return result;
}

} // namespace

QStringList defaultLegacyPortableSettingsRoots()
{
  QStringList roots;
  const QString applicationDir = QCoreApplication::applicationDirPath();
  if (!applicationDir.isEmpty()) {
    roots.append(absoluteClean(QDir(applicationDir).filePath(QStringLiteral(".."))));
  }
  for (const auto location : {QStandardPaths::DownloadLocation, QStandardPaths::DesktopLocation}) {
    const QString path = QStandardPaths::writableLocation(location);
    if (!path.isEmpty()) {
      roots.append(absoluteClean(path));
    }
  }
  roots.removeDuplicates();
  return roots;
}

bool importLegacyPortableSettingsIfPristine(
    const QString &portableSettingsFile, const QStringList &roots, QString *importedFrom
)
{
  if (importedFrom != nullptr) {
    importedFrom->clear();
  }
  if (!QFileInfo(portableSettingsFile).isFile()) {
    return false;
  }

  const QSettings current(portableSettingsFile, QSettings::IniFormat);
  const int currentMode = current.value(QLatin1String(kCoreModeKey)).toInt();
  if (currentMode == 1 || currentMode == 2) {
    return false; // the user already chose a role in this folder
  }

  const QString currentPath = QFileInfo(portableSettingsFile).canonicalFilePath();
  QString bestConfig;
  QDateTime bestModified;
  for (const QString &folder : candidateFolders(roots)) {
    if (!QFileInfo(QDir(folder).filePath(QStringLiteral("deskflow.exe"))).isFile()) {
      continue;
    }
    const QString candidate =
        QDir(QDir(folder).filePath(QStringLiteral("settings"))).filePath(QStringLiteral("Deskflow.conf"));
    const QFileInfo candidateInfo(candidate);
    if (!candidateInfo.isFile() || candidateInfo.canonicalFilePath() == currentPath) {
      continue;
    }
    const QSettings old(candidate, QSettings::IniFormat);
    const int oldMode = old.value(QLatin1String(kCoreModeKey)).toInt();
    if (oldMode != 1 && oldMode != 2) {
      continue;
    }
    if (bestConfig.isEmpty() || candidateInfo.lastModified() > bestModified) {
      bestConfig = candidate;
      bestModified = candidateInfo.lastModified();
    }
  }
  if (bestConfig.isEmpty()) {
    return false;
  }

  const QString oldSettingsDir = QFileInfo(bestConfig).absolutePath();
  const QString newSettingsDir = QFileInfo(portableSettingsFile).absolutePath();

  // TLS and server config first; the new Deskflow.conf is the commit marker so a
  // failed partial copy never makes the next start believe the import succeeded.
  if (!copyTlsDirectory(oldSettingsDir, newSettingsDir)) {
    return false;
  }
  const QStringList oldServerConfigs =
      QDir(oldSettingsDir)
          .entryList(
              QStringList{QStringLiteral("*-server.conf"), QStringLiteral("deskflow-server-swap.conf")}, QDir::Files
          );
  for (const QString &name : oldServerConfigs) {
    if (!copyOverwrite(QDir(oldSettingsDir).filePath(name), QDir(newSettingsDir).filePath(name))) {
      return false;
    }
  }

  QFile source(bestConfig);
  QSaveFile destination(portableSettingsFile);
  if (!source.open(QIODevice::ReadOnly) || !destination.open(QIODevice::WriteOnly)) {
    return false;
  }
  const QByteArray bytes = source.readAll();
  if (destination.write(bytes) != bytes.size() || !destination.commit()) {
    return false;
  }
  if (importedFrom != nullptr) {
    *importedFrom = oldSettingsDir;
  }
  rewriteImportedPaths(portableSettingsFile, oldSettingsDir, newSettingsDir);
  return true;
}

} // namespace deskflow
