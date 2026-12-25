/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QString>
#include <QStringList>

namespace deskflow {

//! Directories where a previous portable Deskflow folder may live: next to the new
//! executable's folder, in Downloads and on the Desktop.
QStringList defaultLegacyPortableSettingsRoots();

/**
 * @brief Import settings from an older Deskflow portable folder into a fresh one.
 *
 * Only runs while the target has no chosen core role (core/coreMode is None/absent).
 * Looks for a sibling/Download/Desktop folder with deskflow.exe and
 * settings/Deskflow.conf where a Client or Server mode was selected; takes the most
 * recently modified such config. Copies Deskflow.conf, the TLS directory and any
 * *-server.conf. A pristine config is never overwritten.
 *
 * @param importedFrom receives the chosen old settings directory, when one was found
 * @return true if settings were imported
 */
bool importLegacyPortableSettingsIfPristine(
    const QString &portableSettingsFile, const QStringList &roots, QString *importedFrom = nullptr
);

} // namespace deskflow
