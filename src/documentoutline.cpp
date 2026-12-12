// SPDX-License-Identifier: GPL-3.0-or-later
#include "documentoutline.h"
#include "i18n.h"
#include "lokdocument.h"

#include <QDateTime>
#include <QHeaderView>
#include <QSignalBlocker>
#include <QTabBar>
#include <QTreeWidget>

DocumentOutline::DocumentOutline(QObject *parent)
    : QObject(parent)
    , m_tabs(new QTabBar)
    , m_tree(new QTreeWidget)
{
    m_tabs->setDocumentMode(true);
    m_tabs->setExpanding(false);
    m_tabs->setDrawBase(true);
    m_tabs->setUsesScrollButtons(true);
    m_tabs->setElideMode(Qt::ElideRight);
    m_tabs->setFocusPolicy(Qt::NoFocus);
    m_tabs->setToolTip(i18n("Divider tabs: one for each Heading 1 in the document"));

    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);
    m_tree->setUniformRowHeights(true);

    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &DocumentOutline::refreshNow);
    connect(m_tabs, &QTabBar::tabBarClicked, this, [this](int tab) {
        if (tab >= 0 && tab < m_tabHeading.size())
            jumpTo(m_tabHeading.at(tab));
    });
    connect(m_tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) {
        jumpTo(item->data(0, Qt::UserRole).toInt());
    });
    connect(m_tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item) {
        jumpTo(item->data(0, Qt::UserRole).toInt());
    });
}

void DocumentOutline::setDocument(LokDocument *doc)
{
    if (m_doc)
        disconnect(m_doc, nullptr, this, nullptr);
    m_doc = doc;
    m_headings.clear();
    if (doc) {
        // Any repaint caused by an edit may have changed the headings.
        connect(doc, &LokDocument::invalidated, this, [this] {
            if (QDateTime::currentMSecsSinceEpoch() > m_quietUntil)
                scheduleRefresh();
        });
        scheduleRefresh(300);
    } else {
        refreshNow();
    }
}

bool DocumentOutline::wanted() const
{
    return m_tabs->isVisibleTo(m_tabs->window()) || m_tree->isVisibleTo(m_tree->window());
}

void DocumentOutline::scheduleRefresh(int delayMs)
{
    m_timer.start(delayMs);
}

void DocumentOutline::refreshNow()
{
    if (m_doc && !wanted()) {
        m_timer.start(2500); // check again later; nobody is looking now
        return;
    }
    const QVector<LokCommands::Heading> fresh = m_doc ? LokCommands::headings(m_doc) : QVector<LokCommands::Heading>();
    // Writing the HTML copy repaints nothing, but give stray invalidations a moment to pass.
    m_quietUntil = QDateTime::currentMSecsSinceEpoch() + 800;

    bool same = fresh.size() == m_headings.size();
    for (int i = 0; same && i < fresh.size(); ++i)
        same = fresh[i].level == m_headings[i].level && fresh[i].text == m_headings[i].text;
    // An empty document still gets its "Document" tab once it is known.
    const bool placeholderStale = fresh.isEmpty() && m_tabs->count() == 1 && m_tabs->tabText(0).isEmpty() && m_doc;
    if (same && m_tabs->count() > 0 && !placeholderStale)
        return;
    m_headings = fresh;

    // Divider tabs: top-level headings (the smallest level present).
    const QSignalBlocker block(m_tabs);
    const int current = m_tabs->currentIndex();
    while (m_tabs->count())
        m_tabs->removeTab(0);
    m_tabHeading.clear();
    int topLevel = 7;
    for (const auto &h : std::as_const(m_headings))
        topLevel = qMin(topLevel, h.level);
    for (int i = 0; i < m_headings.size(); ++i) {
        if (m_headings[i].level != topLevel)
            continue;
        const int tab = m_tabs->addTab(m_headings[i].text);
        m_tabs->setTabToolTip(tab, m_headings[i].text);
        m_tabHeading.append(i);
    }
    if (m_tabs->count() == 0)
        m_tabs->addTab(m_doc ? i18n("Document") : QString());
    m_tabs->setCurrentIndex(qBound(0, current, m_tabs->count() - 1));

    // Outline tree, nested by level.
    m_tree->clear();
    QVector<QTreeWidgetItem *> parents(8, nullptr);
    for (int i = 0; i < m_headings.size(); ++i) {
        const int level = m_headings[i].level;
        QTreeWidgetItem *parent = nullptr;
        for (int l = level - 1; l >= 1 && !parent; --l)
            parent = parents[l];
        auto *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_tree);
        item->setText(0, m_headings[i].text);
        item->setToolTip(0, m_headings[i].text);
        item->setData(0, Qt::UserRole, i);
        parents[level] = item;
        for (int l = level + 1; l < 8; ++l)
            parents[l] = nullptr;
    }
    m_tree->expandAll();
}

void DocumentOutline::jumpTo(int headingIndex)
{
    if (!m_doc || headingIndex < 0 || headingIndex >= m_headings.size())
        return;
    const QString text = m_headings[headingIndex].text;
    int occurrence = 0;
    for (int i = 0; i < headingIndex; ++i)
        if (m_headings[i].text == text)
            ++occurrence;
    Q_EMIT aboutToJump();
    LokCommands::jumpToParagraph(m_doc, text, occurrence);
    const int tab = m_tabHeading.indexOf(headingIndex);
    if (tab >= 0) {
        const QSignalBlocker block(m_tabs);
        m_tabs->setCurrentIndex(tab);
    }
    Q_EMIT jumped();
}
