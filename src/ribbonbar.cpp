// SPDX-License-Identifier: GPL-3.0-or-later
#include "ribbonbar.h"

#include "i18n.h"

#include <QAction>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QTabWidget>
#include <QToolBar>
#include <QVBoxLayout>

RibbonBar::RibbonBar(const QHash<QString, QAction *> &actions, QWidget *parent)
    : QWidget(parent)
    , m_actions(actions)
{
    setObjectName(QStringLiteral("ribbon"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 2, 0, 0);
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("ribbonTabs"));
    m_tabs->setDocumentMode(true);
    m_tabs->setUsesScrollButtons(true);
    layout->addWidget(m_tabs);
    // The theme gives every QToolBar a tinted band and a bottom edge; the button rows inside the ribbon
    // sit on the ribbon itself instead.
    setStyleSheet(QStringLiteral("QToolBar#ribbonRow { background: transparent; border: none; padding: 0; spacing: 1px; }"));

    using G = Group;
    const auto S = [](const char *s) { return QString::fromLatin1(s); };
    m_tabs->addTab(makePage({
                       G{i18n("File"), {S("file_new"), S("file_open"), S("file_save"), S("file_print")}, G::Large},
                       G{i18n("Clipboard"), {S("edit_paste"), S("edit_cut"), S("edit_copy")}, G::Large},
                       G{i18n("Text"), {S("format_bold"), S("format_italic"), S("format_underline"), S("format_strikeout"),
                                        S("|"), S("format_superscript"), S("format_subscript"), S("format_clear")}, G::Small},
                       G{i18n("Paragraph"), {S("format_align_left"), S("format_align_center"), S("format_align_right"),
                                             S("format_align_justify"), S("|"), S("format_bullets"), S("format_numbering"),
                                             S("format_indent_less"), S("format_indent_more")}, G::Small},
                       G{i18n("Editing"), {S("edit_find"), S("edit_replace"), S("|"), S("edit_undo"), S("edit_redo")}, G::Medium},
                   }),
                   i18n("Home"));
    m_tabs->addTab(makePage({
                       G{i18n("Tables"), {S("insert_table")}, G::Large},
                       G{i18n("Pictures"), {S("insert_image")}, G::Large},
                       G{i18n("Pages"), {S("insert_page_break")}, G::Large},
                       G{i18n("Fields"), {S("insert_page_number"), S("insert_page_count")}, G::Large},
                       G{i18n("Notes"), {S("insert_footnote"), S("insert_endnote"), S("insert_note_dialog")}, G::Large},
                       G{i18n("Go To Note"), {S("notes_toggle"), S("|"), S("notes_previous"), S("notes_next")}, G::Medium},
                   }),
                   i18n("Insert"));
    m_tabs->addTab(makePage({
                       G{i18n("Header & Footer"), {S("page_header"), S("page_footer"), S("page_first_different")}, G::Large},
                       G{i18n("Page Numbers"), {S("page_numbers")}, G::Large},
                       G{i18n("Go To"), {S("page_edit_header"), S("page_edit_footer"), S("page_back_to_text")}, G::Large},
                   }),
                   i18n("Page"));
    m_tabs->addTab(makePage({
                       G{i18n("Proofing"), {S("tools_spell_auto"), S("tools_thesaurus")}, G::Large},
                       G{i18n("Comments"), {S("review_comment")}, G::Large},
                       G{QString(), {S("review_comment_previous"), S("review_comment_next"), S("|"), S("review_comments_delete")}, G::Medium},
                       G{i18n("Changes"), {S("review_track")}, G::Large},
                       G{QString(), {S("review_change_previous"), S("review_change_next"), S("|"), S("review_show_marks")}, G::Medium},
                       G{QString(), {S("review_accept"), S("review_reject"), S("|"), S("review_accept_all"), S("review_reject_all")}, G::Medium},
#ifdef HAVE_WEBENGINE
                       G{i18n("Claude"), {S("tools_send_to_claude")}, G::Large},
#endif
                       G{i18n("Settings"), {S("tools_writing_settings")}, G::Large},
                   }),
                   i18n("Review"));
    m_tabs->addTab(makePage({
                       G{i18n("Show"), {S("view_show_infobox"), S("view_show_outline"), S("view_show_logos"),
#ifdef HAVE_WEBENGINE
                                        S("view_show_claude"),
#endif
                                        S("view_divider_tabs")}, G::Large},
                       G{i18n("Zoom"), {S("view_zoom_in"), S("view_zoom_out"), S("|"), S("view_actual_size"),
                                        S("view_zoom_page_width")}, G::Medium},
                       G{i18n("Writing"), {S("view_focus_mode"), S("view_smooth_typing")}, G::Large},
                   }),
                   i18n("View"));
    m_tablePage = makePage({
        G{i18n("Rows & Columns"), {S("table_insert_row_above"), S("table_insert_row_below"), S("table_insert_column_left"),
                                   S("table_insert_column_right")}, G::Large},
        G{i18n("Delete"), {S("table_delete_rows"), S("table_delete_columns"), S("table_delete")}, G::Large},
        G{i18n("Cells"), {S("table_merge_cells")}, G::Large},
    });
    m_tabs->addTab(m_tablePage, i18n("Table"));
    m_tabs->setTabVisible(m_tabs->indexOf(m_tablePage), false);
}

QWidget *RibbonBar::makePage(const QList<Group> &groups)
{
    auto *page = new QWidget(m_tabs);
    auto *row = new QHBoxLayout(page);
    row->setContentsMargins(4, 2, 4, 2);
    row->setSpacing(4);
    for (int i = 0; i < groups.size(); ++i) {
        if (i > 0) {
            auto *line = new QFrame(page);
            line->setFrameShape(QFrame::VLine);
            line->setFrameShadow(QFrame::Sunken);
            row->addWidget(line);
        }
        row->addWidget(makeGroup(groups.at(i)));
    }
    row->addStretch(1);
    return page;
}

QWidget *RibbonBar::makeGroup(const Group &group)
{
    auto *box = new QWidget;
    auto *column = new QVBoxLayout(box);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);

    const auto newRow = [&] {
        auto *bar = new QToolBar(box);
        bar->setObjectName(QStringLiteral("ribbonRow"));
        bar->setMovable(false);
        bar->setFloatable(false);
        if (group.size == Group::Large) {
            bar->setIconSize(QSize(32, 32));
            bar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        } else if (group.size == Group::Medium) {
            bar->setIconSize(QSize(16, 16));
            bar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        } else {
            bar->setIconSize(QSize(16, 16));
            bar->setToolButtonStyle(Qt::ToolButtonIconOnly);
        }
        column->addWidget(bar);
        return bar;
    };

    QToolBar *bar = newRow();
    for (const QString &name : group.actions) {
        if (name == QLatin1String("|")) {
            bar = newRow();
        } else if (QAction *a = m_actions.value(name)) {
            bar->addAction(a);
        } else {
            qWarning("Ribbon: no action %s", qPrintable(name));
        }
    }
    column->addStretch(1);

    auto *title = new QLabel(group.title, box);
    title->setObjectName(QStringLiteral("ribbonGroupTitle"));
    title->setAlignment(Qt::AlignHCenter);
    QFont small = title->font();
    small.setPointSizeF(small.pointSizeF() * 0.85);
    title->setFont(small);
    title->setEnabled(false); // drawn in the muted text color
    column->addWidget(title);
    return box;
}

void RibbonBar::showTableTab(bool show)
{
    const int index = m_tabs->indexOf(m_tablePage);
    if (m_tabs->isTabVisible(index) == show)
        return;
    m_tabs->setTabVisible(index, show);
    if (!show && m_tabs->currentIndex() == index)
        m_tabs->setCurrentIndex(0);
}
