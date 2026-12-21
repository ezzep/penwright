// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QStringList>
#include <QWidget>

class QAction;
class QTabWidget;

// A tabbed command bar (Home, Insert, Page, Review, View, plus Table while the cursor is in a table).
// It shows the same actions as the menus and the classic SmartIcon toolbars, grouped by task with labels.
class RibbonBar : public QWidget
{
    Q_OBJECT
public:
    explicit RibbonBar(const QHash<QString, QAction *> &actions, QWidget *parent = nullptr);

    // The Table tab only appears while the cursor is in a table.
    void showTableTab(bool show);
    QTabWidget *tabs() const { return m_tabs; }

private:
    struct Group {
        QString title;
        QStringList actions; // action names; "|" starts a new column of small buttons
        enum Size { Small, Medium, Large } size = Small; // icons only; small icons with labels; big icons, label under
    };
    QWidget *makePage(const QList<Group> &groups);
    QWidget *makeGroup(const Group &group);

    const QHash<QString, QAction *> &m_actions;
    QTabWidget *m_tabs = nullptr;
    QWidget *m_tablePage = nullptr;
};
