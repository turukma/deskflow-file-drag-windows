/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/PortableSettingsImport.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

namespace {

void writeText(const QString &path, const QByteArray &data)
{
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write(data);
}

QByteArray configWithMode(int mode)
{
  return QStringLiteral("[core]\ncoreMode=%1\n[client]\nremoteHost=192.168.1.50\n").arg(mode).toUtf8();
}

} // namespace

class PortableSettingsImportTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void importsNewestPristinePortableSettings();
  void doesNotOverwriteChosenMode();
  void ignoresOldConfigWithoutMode();
};

void PortableSettingsImportTests::importsNewestPristinePortableSettings()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QDir root(dir.path());

  const QDir oldFolder(root.filePath(QStringLiteral("Deskflow-FileDrag-old")));
  QVERIFY(QDir().mkpath(oldFolder.filePath(QStringLiteral("settings/tls"))));
  writeText(oldFolder.filePath(QStringLiteral("deskflow.exe")), "old binary placeholder");
  writeText(oldFolder.filePath(QStringLiteral("settings/Deskflow.conf")), configWithMode(1));
  writeText(oldFolder.filePath(QStringLiteral("settings/tls/trusted-servers")), "old trusted server");
  writeText(oldFolder.filePath(QStringLiteral("settings/Deskflow-server.conf")), "[screens]\n");

  const QDir newFolder(root.filePath(QStringLiteral("Deskflow-new")));
  const QString newConfig = newFolder.filePath(QStringLiteral("settings/Deskflow.conf"));
  writeText(newFolder.filePath(QStringLiteral("deskflow.exe")), "new binary placeholder");
  writeText(newConfig, configWithMode(0));

  QString importedFrom;
  QVERIFY(deskflow::importLegacyPortableSettingsIfPristine(newConfig, {root.path()}, &importedFrom));
  QCOMPARE(QDir::cleanPath(importedFrom), QDir::cleanPath(oldFolder.filePath(QStringLiteral("settings"))));

  const QSettings imported(newConfig, QSettings::IniFormat);
  QCOMPARE(imported.value(QStringLiteral("core/coreMode")).toInt(), 1);
  QCOMPARE(imported.value(QStringLiteral("client/remoteHost")).toString(), QStringLiteral("192.168.1.50"));
  QVERIFY(QFileInfo::exists(newFolder.filePath(QStringLiteral("settings/tls/trusted-servers"))));
  QVERIFY(QFileInfo::exists(newFolder.filePath(QStringLiteral("settings/Deskflow-server.conf"))));
}

void PortableSettingsImportTests::doesNotOverwriteChosenMode()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QDir root(dir.path());
  const QDir oldFolder(root.filePath(QStringLiteral("Old")));
  QVERIFY(QDir().mkpath(oldFolder.filePath(QStringLiteral("settings"))));
  writeText(oldFolder.filePath(QStringLiteral("deskflow.exe")), "old");
  writeText(oldFolder.filePath(QStringLiteral("settings/Deskflow.conf")), configWithMode(1));

  const QDir newFolder(root.filePath(QStringLiteral("New")));
  const QString newConfig = newFolder.filePath(QStringLiteral("settings/Deskflow.conf"));
  writeText(newConfig, configWithMode(2));

  QString importedFrom = QStringLiteral("unchanged");
  QVERIFY(!deskflow::importLegacyPortableSettingsIfPristine(newConfig, {root.path()}, &importedFrom));
  QVERIFY(importedFrom.isEmpty());
  const QSettings current(newConfig, QSettings::IniFormat);
  QCOMPARE(current.value(QStringLiteral("core/coreMode")).toInt(), 2);
  QVERIFY(!QFileInfo::exists(newFolder.filePath(QStringLiteral("settings/tls/trusted-servers"))));
}

void PortableSettingsImportTests::ignoresOldConfigWithoutMode()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QDir root(dir.path());
  const QDir oldFolder(root.filePath(QStringLiteral("Old")));
  QVERIFY(QDir().mkpath(oldFolder.filePath(QStringLiteral("settings"))));
  writeText(oldFolder.filePath(QStringLiteral("deskflow.exe")), "old");
  writeText(oldFolder.filePath(QStringLiteral("settings/Deskflow.conf")), configWithMode(0));

  const QDir newFolder(root.filePath(QStringLiteral("New")));
  const QString newConfig = newFolder.filePath(QStringLiteral("settings/Deskflow.conf"));
  writeText(newConfig, configWithMode(0));

  QVERIFY(!deskflow::importLegacyPortableSettingsIfPristine(newConfig, {root.path()}));
  const QSettings current(newConfig, QSettings::IniFormat);
  QCOMPARE(current.value(QStringLiteral("core/coreMode")).toInt(), 0);
}

QTEST_GUILESS_MAIN(PortableSettingsImportTests)
#include "PortableSettingsImportTests.moc"
