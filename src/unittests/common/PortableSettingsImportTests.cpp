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
  void rewritesPathsAfterImport();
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

void PortableSettingsImportTests::rewritesPathsAfterImport()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QDir root(dir.path());
  const QDir oldFolder(root.filePath(QStringLiteral("Old")));
  QVERIFY(QDir().mkpath(oldFolder.filePath(QStringLiteral("settings/tls"))));
  writeText(oldFolder.filePath(QStringLiteral("deskflow.exe")), "old");
  writeText(oldFolder.filePath(QStringLiteral("settings/tls/deskflow.pem")), "old certificate");
  writeText(oldFolder.filePath(QStringLiteral("settings/deskflow-server-swap.conf")), "section: links\n");

  QSettings oldConf(oldFolder.filePath(QStringLiteral("settings/Deskflow.conf")), QSettings::IniFormat);
  oldConf.setValue(QStringLiteral("core/coreMode"), 1);
  oldConf.setValue(
      QStringLiteral("security/certificate"), oldFolder.filePath(QStringLiteral("settings/tls/deskflow.pem"))
  );
  oldConf.setValue(QStringLiteral("log/file"), oldFolder.filePath(QStringLiteral("deskflow.log")));
  oldConf.setValue(QStringLiteral("server/externalConfig"), true);
  oldConf.setValue(
      QStringLiteral("server/externalConfigFile"),
      oldFolder.filePath(QStringLiteral("settings/deskflow-server-swap.conf"))
  );
  oldConf.sync();

  const QDir newFolder(root.filePath(QStringLiteral("New")));
  const QString newConfig = newFolder.filePath(QStringLiteral("settings/Deskflow.conf"));
  QSettings newConf(newConfig, QSettings::IniFormat);
  newConf.setValue(QStringLiteral("core/coreMode"), 0);
  newConf.sync();

  QVERIFY(deskflow::importLegacyPortableSettingsIfPristine(newConfig, {root.path()}));
  const QSettings imported(newConfig, QSettings::IniFormat);
  QCOMPARE(
      QDir::cleanPath(imported.value(QStringLiteral("security/certificate")).toString()),
      QDir::cleanPath(newFolder.filePath(QStringLiteral("settings/tls/deskflow.pem")))
  );
  QCOMPARE(
      QDir::cleanPath(imported.value(QStringLiteral("log/file")).toString()),
      QDir::cleanPath(newFolder.filePath(QStringLiteral("deskflow.log")))
  );
  QCOMPARE(
      QDir::cleanPath(imported.value(QStringLiteral("server/externalConfigFile")).toString()),
      QDir::cleanPath(newFolder.filePath(QStringLiteral("settings/deskflow-server-swap.conf")))
  );
  QVERIFY(QFileInfo::exists(newFolder.filePath(QStringLiteral("settings/deskflow-server-swap.conf"))));
  QVERIFY(QFileInfo::exists(newFolder.filePath(QStringLiteral("settings/tls/deskflow.pem"))));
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
