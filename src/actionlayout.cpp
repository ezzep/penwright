// SPDX-License-Identifier: GPL-3.0-or-later
#include "actionlayout.h"

#include <QAction>
#include <QCoreApplication>
#include <QFile>
#include <QMainWindow>
#include <QMenuBar>
#include <QToolBar>
#include <QXmlStreamReader>

namespace ActionLayout
{
void build(QMainWindow *window, const QString &rcPath, const QHash<QString, QAction *> &actions)
{
    QFile file(rcPath);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning("Cannot read UI layout %s", qPrintable(rcPath));
        return;
    }

    QXmlStreamReader xml(&file);
    QMenu *menu = nullptr;
    QList<QMenu *> parents; // open menus, for submenus
    QToolBar *toolbar = nullptr;
    const auto addEntry = [&](QAction *action) {
        if (menu)
            menu->addAction(action);
        else if (toolbar)
            toolbar->addAction(action);
    };

    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const auto name = xml.name();
            if (name == QLatin1String("Menu")) {
                if (menu)
                    parents.append(menu);
                menu = new QMenu(window);
                menu->setObjectName(xml.attributes().value(QLatin1String("name")).toString());
            } else if (name == QLatin1String("ToolBar")) {
                toolbar = new QToolBar(window);
                toolbar->setObjectName(xml.attributes().value(QLatin1String("name")).toString());
                toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);
#ifndef Q_OS_WIN // Windows keeps the style's larger SmartIcons
                if (const int size = xml.attributes().value(QLatin1String("iconSize")).toInt(); size > 0)
                    toolbar->setIconSize(QSize(size, size));
#endif
                window->addToolBar(toolbar);
            } else if (name == QLatin1String("text")) {
                const QString text = QCoreApplication::translate("penwright", xml.readElementText().toUtf8().constData());
                if (menu)
                    menu->setTitle(text);
                else if (toolbar)
                    toolbar->setWindowTitle(text);
            } else if (name == QLatin1String("Action")) {
                if (QAction *a = actions.value(xml.attributes().value(QLatin1String("name")).toString()))
                    addEntry(a);
            } else if (name == QLatin1String("Separator")) {
                if (menu)
                    menu->addSeparator();
                else if (toolbar)
                    toolbar->addSeparator();
            }
        } else if (xml.isEndElement()) {
            if (xml.name() == QLatin1String("Menu") && menu) {
                if (!parents.isEmpty()) {
                    QMenu *parent = parents.takeLast();
                    parent->addMenu(menu);
                    menu = parent;
                } else {
                    window->menuBar()->addMenu(menu);
                    menu = nullptr;
                }
            } else if (xml.name() == QLatin1String("ToolBar")) {
                toolbar = nullptr;
            }
        }
    }
    if (xml.hasError())
        qWarning("UI layout %s: %s", qPrintable(rcPath), qPrintable(xml.errorString()));
}
}
