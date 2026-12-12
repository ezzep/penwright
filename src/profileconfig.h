// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>

/// Edits the LibreOffice profile's registrymodifications.xcu, where LibreOffice keeps
/// every setting changed from its defaults. It is read once, when the engine starts.
namespace ProfileConfig
{
/// The file's text, or empty if there is none yet.
QString read(const QString &profileDir);
/// Writes @p items (complete <item> elements) into the file. An existing item with the
/// same path and property or node name is replaced; everything else is kept.
bool merge(const QString &profileDir, const QStringList &items, QString *error = nullptr);
/// One <item> that sets a property.
QString propItem(const QString &path, const QString &name, const QString &value);
}
