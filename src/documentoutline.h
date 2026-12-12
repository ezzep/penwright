// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVector>

#include "lokcommands.h"

class LokDocument;
class QTabBar;
class QTreeWidget;

/// Keeps the document's headings current and shows them two ways:
/// divider tabs (one per top-level heading, as Word Pro's divisions) and an outline tree.
class DocumentOutline : public QObject
{
    Q_OBJECT
public:
    explicit DocumentOutline(QObject *parent = nullptr);

    QTabBar *tabBar() const { return m_tabs; }
    QTreeWidget *tree() const { return m_tree; }

    void setDocument(LokDocument *doc);
    /// Re-reads headings soon (debounced). Call after edits.
    void scheduleRefresh(int delayMs = 2500);
    void refreshNow();
    const QVector<LokCommands::Heading> &headings() const { return m_headings; }

Q_SIGNALS:
    /// The cursor was moved to a heading; the view should take focus.
    void jumped();
    void aboutToJump();

private:
    void jumpTo(int headingIndex);
    bool wanted() const;

    QPointer<LokDocument> m_doc;
    QTabBar *m_tabs;
    QTreeWidget *m_tree;
    QTimer m_timer;
    QVector<LokCommands::Heading> m_headings;
    QVector<int> m_tabHeading; // tab index -> heading index
    qint64 m_quietUntil = 0;
};
