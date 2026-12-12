// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QString>

class QAction;
class QMainWindow;

/// Builds the menu bar and toolbar from penwrightui.rc for the plain Qt build,
/// so both builds share one layout file. (The KDE build uses KXmlGui instead.)
namespace ActionLayout
{
void build(QMainWindow *window, const QString &rcPath, const QHash<QString, QAction *> &actions);
}
