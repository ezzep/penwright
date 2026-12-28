// SPDX-License-Identifier: GPL-3.0-or-later
#include "mainwindow.h"
#include "actionlayout.h"
#include "convertdialog.h"
#include "documentoutline.h"
#include "documentprinter.h"
#include "findreplacebar.h"
#include "documentview.h"
#include "infobox.h"
#include "logospanel.h"
#ifdef HAVE_WEBENGINE
#include "claudepanel.h"
#endif
#include "languagetoolserver.h"
#include "lokengine.h"
#include "writingtools.h"
#include "lokcommands.h"
#include "notedialog.h"
#include "notes.h"
#include "pagenumberdialog.h"
#include "pickerbutton.h"
#include "review.h"
#include "reviewmargin.h"
#include "ribbonbar.h"
#include "shortcutsdialog.h"
#include "theme.h"
#include <QActionGroup>
#include "unoargs.h"
#include "i18n.h"
#include "lokdocument.h"
#include "lokkeys.h"

#include <LibreOfficeKit/LibreOfficeKitEnums.h>

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QUrl>
#include <QCloseEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QMimeData>
#include <QStatusBar>
#include <QStandardPaths>
#include <QToolButton>
#include <QTimer>
#include <QDockWidget>
#include <QInputDialog>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QVBoxLayout>
#include <QRegularExpression>
#include <QSettings>
#include <QSlider>
#include <QTabBar>
#include <QToolBar>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWindow>
#include <QPrintDialog>
#include <QPrintPreviewDialog>
#include <QPaintEngine>
#include <QPrinter>
#include <cmath>

#ifdef HAVE_KF6
#include <KActionCollection>
#endif

namespace
{
const QString OdtFilter = QStringLiteral("OpenDocument Text (*.odt)");
const QString DocxFilter = QStringLiteral("Word Document (*.docx)");
const QString RtfFilter = QStringLiteral("Rich Text (*.rtf)");
const QString TxtFilter = QStringLiteral("Plain Text (*.txt)");

/// Formats "Save" can write back in place; anything else (.lwp, .doc, ...) goes through "Save As".
QString saveFormatFor(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == QLatin1String("odt") || ext == QLatin1String("docx") || ext == QLatin1String("rtf")
        || ext == QLatin1String("txt"))
        return ext;
    return {};
}

QString openFilters()
{
    return i18n("Documents (*.odt *.docx *.doc *.lwp *.rtf *.txt *.fodt *.ott *.dotx);;"
                "OpenDocument Text (*.odt);;Word (*.docx *.doc);;Lotus Word Pro (*.lwp);;All files (*)");
}

QString documentsDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
}
}

MainWindow::MainWindow(QWidget *parent)
    : MainWindowBase(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setAcceptDrops(true);

    m_view = new DocumentView(this);
    m_review = new ReviewMargin(m_view);
    m_outline = new DocumentOutline(this);
    auto *central = new QWidget(this);
    auto *column = new QVBoxLayout(central);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addWidget(m_outline->tabBar());
    m_findBar = new FindReplaceBar(central);
    column->addWidget(m_findBar);
    column->addWidget(m_view, 1);
    connect(m_findBar, &FindReplaceBar::closed, m_view, [this] { m_view->setFocus(); });
    setCentralWidget(central);
    connect(m_outline, &DocumentOutline::aboutToJump, m_view, &DocumentView::bringNextCursorToTop);
    connect(m_outline, &DocumentOutline::jumped, m_view, [this] { m_view->setFocus(); });

    setupActions();
    setupStatusBar();

    m_infoBox = new InfoBox(m_actions, this);
    m_infoDock = new QDockWidget(i18n("InfoBox"), this);
    m_infoDock->setObjectName(QStringLiteral("infoBoxDock"));
    m_infoDock->setWidget(m_infoBox);
    addDockWidget(Qt::RightDockWidgetArea, m_infoDock);

    m_outlineDock = new QDockWidget(i18n("Outline"), this);
    m_outlineDock->setObjectName(QStringLiteral("outlineDock"));
    m_outlineDock->setWidget(m_outline->tree());
    addDockWidget(Qt::LeftDockWidgetArea, m_outlineDock);
    m_outlineDock->hide();
    connect(m_outlineDock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        if (visible)
            m_outline->scheduleRefresh(100);
    });

    // Logos library: docks on any side, top or bottom, or floats.
    m_logos = new LogosPanel(this);
    m_logosDock = new QDockWidget(i18n("Logos Library"), this);
    m_logosDock->setObjectName(QStringLiteral("logosDock"));
    m_logosDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_logosDock->setWidget(m_logos);
    addDockWidget(Qt::RightDockWidgetArea, m_logosDock);
    m_logosDock->hide();
    connect(m_logosDock, &QDockWidget::dockLocationChanged, this, [this](Qt::DockWidgetArea area) {
        m_logos->setHorizontal(!m_logosDock->isFloating()
                               && (area == Qt::TopDockWidgetArea || area == Qt::BottomDockWidgetArea));
    });
    connect(m_logosDock, &QDockWidget::topLevelChanged, this, [this](bool floating) {
        const Qt::DockWidgetArea area = dockWidgetArea(m_logosDock);
        m_logos->setHorizontal(!floating && (area == Qt::TopDockWidgetArea || area == Qt::BottomDockWidgetArea));
    });

#ifdef HAVE_WEBENGINE
    // Claude: starts on the left, where it gets the full height beside the page.
    m_claude = new ClaudePanel(this);
    m_claudeDock = new QDockWidget(i18n("Claude"), this);
    m_claudeDock->setObjectName(QStringLiteral("claudeDock"));
    m_claudeDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_claudeDock->setWidget(m_claude);
    addDockWidget(Qt::LeftDockWidgetArea, m_claudeDock);
    m_claudeDock->hide();
    connect(m_claude, &ClaudePanel::sendSelectionRequested, this, &MainWindow::sendSelectionToClaude);
#endif

    QAction *showInfo = m_infoDock->toggleViewAction();
    showInfo->setText(i18n("Show &InfoBox"));
    showInfo->setIcon(QIcon::fromTheme(QStringLiteral("document-properties")));
    showInfo->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_I));
    QAction *showOutline = m_outlineDock->toggleViewAction();
    showOutline->setText(i18n("Show &Outline"));
    showOutline->setIcon(QIcon::fromTheme(QStringLiteral("view-list-tree")));
    QAction *showLogos = m_logosDock->toggleViewAction();
    showLogos->setText(i18n("Show &Logos Library"));
    showLogos->setIcon(QIcon::fromTheme(QStringLiteral("bookmarks")));
    showLogos->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L));
    QList<std::pair<QString, QAction *>> panelActions{{QStringLiteral("view_show_infobox"), showInfo},
                                                      {QStringLiteral("view_show_outline"), showOutline},
                                                      {QStringLiteral("view_show_logos"), showLogos}};
#ifdef HAVE_WEBENGINE
    QAction *showClaude = m_claudeDock->toggleViewAction();
    showClaude->setText(i18n("Show &Claude"));
    showClaude->setIcon(QIcon::fromTheme(QStringLiteral("dialog-messages")));
    showClaude->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_K));
    panelActions.append({QStringLiteral("view_show_claude"), showClaude});
#endif
    for (const auto &[name, action] : std::as_const(panelActions)) {
#ifdef HAVE_KF6
        actionCollection()->addAction(name, action);
        actionCollection()->setDefaultShortcut(action, action->shortcut());
#else
        action->setObjectName(name);
        action->setProperty("defaultShortcut", action->shortcut());
        action->setShortcut(ShortcutsDialog::saved(name, action->shortcut()));
        QWidget::addAction(action);
#endif
        m_actions.insert(name, action);
    }

#ifdef HAVE_KF6
    setupGUI(QSize(1100, 850), Default, QStringLiteral("penwrightui.rc"));
#else
    ActionLayout::build(this, QStringLiteral(":/kxmlgui5/penwright/penwrightui.rc"), m_actions);
    QMenu *help = menuBar()->addMenu(i18n("&Help"));
    help->addAction(i18n("About &Penwright"), this, [this] {
        QMessageBox::about(this, i18n("About Penwright"),
                           i18n("<b>Penwright</b> %1<br>A word processor with a classic layout, "
                                "built on the LibreOffice engine.",
                                QStringLiteral(PENWRIGHT_VERSION)));
    });
    help->addAction(i18n("About &Qt"), qApp, &QApplication::aboutQt);
    resize(1100, 850);
    restoreState(QSettings().value(QStringLiteral("MainWindow/state")).toByteArray());
#endif
    {
        const Qt::DockWidgetArea area = dockWidgetArea(m_logosDock);
        m_logos->setHorizontal(!m_logosDock->isFloating()
                               && (area == Qt::TopDockWidgetArea || area == Qt::BottomDockWidgetArea));
    }

    setupRibbon();

    connect(&Theme::instance(), &Theme::changed, this, &MainWindow::applyTheme);
    applyTheme();
}

void MainWindow::setupRibbon()
{
    // Shorter labels for the ribbon's buttons; menus keep the full text.
    const std::pair<const char *, QString> labels[] = {
        {"page_first_different", i18n("Title Page")},
        {"tools_spell_auto", i18n("Check Spelling")},
        {"tools_writing_settings", i18n("Writing Tools")},
        {"view_show_infobox", i18n("InfoBox")},
        {"view_show_outline", i18n("Outline")},
        {"view_show_logos", i18n("Logos Library")},
        {"view_show_claude", i18n("Claude")},
        {"tools_send_to_claude", i18n("Send to Claude")},
        {"view_divider_tabs", i18n("Divider Tabs")},
        {"insert_page_number", i18n("Page Number")},
        {"insert_page_count", i18n("Page Count")},
        {"insert_note_dialog", i18n("Note Options")},
        {"view_show_review", i18n("Comments")},
        {"review_comments_delete", i18n("Delete All")},
        {"review_comment_next", i18n("Next")},
        {"review_comment_previous", i18n("Previous")},
        {"review_show_marks", i18n("Show in Text")},
        {"review_change_next", i18n("Next")},
        {"review_change_previous", i18n("Previous")},
        {"review_accept", i18n("Accept")},
        {"review_reject", i18n("Reject")},
        {"review_accept_all", i18n("Accept All")},
        {"review_reject_all", i18n("Reject All")},
    };
    for (const auto &[name, label] : labels) {
        if (QAction *a = m_actions.value(QString::fromLatin1(name)))
            a->setIconText(label);
    }
    // The ribbon's big buttons need an icon each.
    const std::pair<const char *, const char *> icons[] = {
        {"page_header", "align-vertical-top"},       {"page_footer", "align-vertical-bottom"},
        {"page_first_different", "view-pages-single"}, {"insert_page_number", "draw-number"},
        {"insert_page_count", "document-multiple"},  {"view_smooth_typing", "smooth"},
        {"insert_note_dialog", "configure"},
    };
    for (const auto &[name, icon] : icons) {
        if (QAction *a = m_actions.value(QString::fromLatin1(name)); a && a->icon().isNull())
            a->setIcon(QIcon::fromTheme(QString::fromLatin1(icon)));
    }

    compactSmartIcons();
    m_ribbon = new RibbonBar(m_actions, this);
    m_ribbonBar = new QToolBar(i18n("Ribbon"), this);
    m_ribbonBar->setObjectName(QStringLiteral("ribbonToolBar"));
    m_ribbonBar->setMovable(false);
    m_ribbonBar->setFloatable(false);
    m_ribbonBar->setAllowedAreas(Qt::TopToolBarArea);
    m_ribbonBar->addWidget(m_ribbon);
    addToolBarBreak(Qt::TopToolBarArea);
    addToolBar(Qt::TopToolBarArea, m_ribbonBar);
    m_ribbon->showTableTab(m_inTable);
    setToolbarStyle(QSettings().value(QStringLiteral("Appearance/toolbarStyle")).toString() == QLatin1String("ribbon"));
}

// Classic: the compact SmartIcon rows. Ribbon: tabs of labeled button groups.
void MainWindow::setToolbarStyle(bool ribbon)
{
    if (QAction *a = m_actions.value(ribbon ? QStringLiteral("view_toolbar_ribbon") : QStringLiteral("view_toolbar_classic")))
        a->setChecked(true);
    if (!m_ribbonBar)
        return;
    QSettings().setValue(QStringLiteral("Appearance/toolbarStyle"), ribbon ? QStringLiteral("ribbon") : QStringLiteral("classic"));
    if (m_focus.active) { // applied when focus mode ends
        for (QToolBar *bar : findChildren<QToolBar *>(Qt::FindDirectChildrenOnly))
            m_focus.visible.insert(bar, (bar == m_ribbonBar) == ribbon);
        return;
    }
    for (QToolBar *bar : findChildren<QToolBar *>(Qt::FindDirectChildrenOnly))
        bar->setVisible((bar == m_ribbonBar) == ribbon);
}

// The SmartIcons are small and unlabeled, like Word Pro's. KDE's main toolbar would otherwise follow
// the desktop's "text beside icons" setting, which the rc file's iconText alone doesn't override.
void MainWindow::compactSmartIcons()
{
#ifndef Q_OS_WIN // Windows keeps the style's larger SmartIcons
    for (const char *name : {"mainToolBar", "contextToolBar"}) {
        if (auto *bar = findChild<QToolBar *>(QString::fromLatin1(name), Qt::FindDirectChildrenOnly)) {
            bar->setToolButtonStyle(Qt::ToolButtonIconOnly);
            bar->setIconSize(QSize(16, 16));
        }
    }
#endif
}

MainWindow::~MainWindow()
{
    m_review->setDocument(nullptr);
    m_view->setDocument(nullptr);
}

QAction *MainWindow::addAction(const QString &name, const QString &text, const QString &icon,
                               const QKeySequence &shortcut, std::function<void()> slot)
{
    auto *action = new QAction(QIcon::fromTheme(icon), text, this);
    action->setObjectName(name);
    connect(action, &QAction::triggered, this, [slot] { slot(); });
#ifdef HAVE_KF6
    actionCollection()->addAction(name, action);
    actionCollection()->setDefaultShortcut(action, shortcut);
#else
    action->setProperty("defaultShortcut", shortcut);
    action->setShortcut(ShortcutsDialog::saved(name, shortcut));
    QWidget::addAction(action);
#endif
    m_actions.insert(name, action);
    return action;
}

QAction *MainWindow::addUnoAction(const QString &name, const QString &text, const QString &icon,
                                  const QKeySequence &shortcut, const QByteArray &command, bool checkable,
                                  const QByteArray &args)
{
    QAction *action = addAction(name, text, icon, shortcut, [this, command, args] {
        if (m_doc)
            m_doc->uno(command, args);
    });
    action->setCheckable(checkable);
    if (checkable) {
        // The engine reports the real state back; don't let Qt flip the check mark on its own.
        connect(action, &QAction::triggered, action, [this, action, command] {
            if (m_doc)
                action->setChecked(m_doc->state(QString::fromLatin1(command)) == QLatin1String("true"));
        });
    }
    m_unoActions.insert(QString::fromLatin1(command), action);
    return action;
}

void MainWindow::setupActions()
{
    addAction(QStringLiteral("file_new"), i18n("&New"), QStringLiteral("document-new"),
              QKeySequence::New, [this] { newDocument(); });
    addAction(QStringLiteral("file_open"), i18n("&Open…"), QStringLiteral("document-open"),
              QKeySequence::Open, [this] { openDocument(); });
    addAction(QStringLiteral("file_save"), i18n("&Save"), QStringLiteral("document-save"),
              QKeySequence::Save, [this] { save(); });
    addAction(QStringLiteral("file_save_as"), i18n("Save &As…"), QStringLiteral("document-save-as"),
              QKeySequence::SaveAs, [this] { saveAs(); });
    addAction(QStringLiteral("file_export_pdf"), i18n("&Export as PDF…"), QStringLiteral("document-export"),
              QKeySequence(), [this] { exportPdf(); });
    addAction(QStringLiteral("file_print"), i18n("&Print…"), QStringLiteral("document-print"),
              QKeySequence::Print, [this] { print(); });
    addAction(QStringLiteral("file_print_preview"), i18n("Print Pre&view…"), QStringLiteral("document-print-preview"),
              QKeySequence(), [this] { printPreview(); });
    addAction(QStringLiteral("file_convert_batch"), i18n("Con&vert Word Pro Files…"), QStringLiteral("document-save-all"),
              QKeySequence(), [] { showConvertDialog(); });
    addAction(QStringLiteral("file_close"), i18n("&Close"), QStringLiteral("document-close"),
              QKeySequence::Close, [this] { close(); });
    addAction(QStringLiteral("file_quit"), i18n("&Quit"), QStringLiteral("application-exit"),
              QKeySequence::Quit, [] { QApplication::closeAllWindows(); });

    addAction(QStringLiteral("edit_undo"), i18n("&Undo"), QStringLiteral("edit-undo"),
              QKeySequence::Undo, [this] { if (m_doc) m_doc->uno(".uno:Undo"); });
    addAction(QStringLiteral("edit_redo"), i18n("Re&do"), QStringLiteral("edit-redo"),
              QKeySequence::Redo, [this] { if (m_doc) m_doc->uno(".uno:Redo"); });
    addAction(QStringLiteral("edit_cut"), i18n("Cu&t"), QStringLiteral("edit-cut"),
              QKeySequence::Cut, [this] { cut(); });
    addAction(QStringLiteral("edit_copy"), i18n("&Copy"), QStringLiteral("edit-copy"),
              QKeySequence::Copy, [this] { copy(); });
    addAction(QStringLiteral("edit_paste"), i18n("&Paste"), QStringLiteral("edit-paste"),
              QKeySequence::Paste, [this] { paste(); });
    addAction(QStringLiteral("edit_select_all"), i18n("Select &All"), QStringLiteral("edit-select-all"),
              QKeySequence::SelectAll, [this] { if (m_doc) m_doc->uno(".uno:SelectAll"); });

    addAction(QStringLiteral("edit_find"), i18n("&Find…"), QStringLiteral("edit-find"),
              QKeySequence::Find, [this] { showFindReplace(false); });
    addAction(QStringLiteral("edit_replace"), i18n("Find && &Replace…"), QStringLiteral("edit-find-replace"),
              QKeySequence(Qt::CTRL | Qt::Key_H), [this] { showFindReplace(true); });
    addAction(QStringLiteral("edit_find_next"), i18n("Find &Next"), QStringLiteral("go-down-search"),
              QKeySequence(Qt::Key_F3), [this] { m_findBar->findNext(); });
    addAction(QStringLiteral("edit_find_previous"), i18n("Find Pre&vious"), QStringLiteral("go-up-search"),
              QKeySequence(Qt::SHIFT | Qt::Key_F3), [this] { m_findBar->findPrevious(); });

    addAction(QStringLiteral("view_zoom_in"), i18n("Zoom &In"), QStringLiteral("zoom-in"),
              QKeySequence::ZoomIn, [this] { m_view->zoomIn(); });
    addAction(QStringLiteral("view_zoom_out"), i18n("Zoom &Out"), QStringLiteral("zoom-out"),
              QKeySequence::ZoomOut, [this] { m_view->zoomOut(); });
    addAction(QStringLiteral("view_actual_size"), i18n("Zoom to &100%"), QStringLiteral("zoom-original"),
              QKeySequence(Qt::CTRL | Qt::Key_0), [this] { m_view->setZoom(1.0); });
    addAction(QStringLiteral("view_zoom_page_width"), i18n("Zoom to Page &Width"), QStringLiteral("zoom-fit-width"),
              QKeySequence(), [this] { m_view->zoomToPageWidth(); });

    const auto toggle = [this](const char *name, const QString &text, const char *icon, const QKeySequence &key,
                               const char *command) {
        return addUnoAction(QString::fromLatin1(name), text, QString::fromLatin1(icon), key, command, true);
    };
    const auto command = [this](const char *name, const QString &text, const char *icon, const QKeySequence &key,
                                const char *cmd) {
        return addUnoAction(QString::fromLatin1(name), text, QString::fromLatin1(icon), key, cmd, false);
    };

    toggle("format_bold", i18n("&Bold"), "format-text-bold", QKeySequence::Bold, ".uno:Bold");
    toggle("format_italic", i18n("&Italic"), "format-text-italic", QKeySequence::Italic, ".uno:Italic");
    toggle("format_underline", i18n("&Underline"), "format-text-underline", QKeySequence::Underline, ".uno:Underline");
    toggle("format_strikeout", i18n("&Strikethrough"), "format-text-strikethrough", QKeySequence(), ".uno:Strikeout");
    toggle("format_superscript", i18n("Su&perscript"), "format-text-superscript",
           QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P), ".uno:SuperScript");
    toggle("format_subscript", i18n("Su&bscript"), "format-text-subscript",
           QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_B), ".uno:SubScript");
    toggle("format_align_left", i18n("Align &Left"), "format-justify-left", QKeySequence(Qt::CTRL | Qt::Key_L), ".uno:LeftPara");
    toggle("format_align_center", i18n("&Center"), "format-justify-center", QKeySequence(Qt::CTRL | Qt::Key_E), ".uno:CenterPara");
    toggle("format_align_right", i18n("Align &Right"), "format-justify-right", QKeySequence(Qt::CTRL | Qt::Key_R), ".uno:RightPara");
    toggle("format_align_justify", i18n("&Justify"), "format-justify-fill", QKeySequence(Qt::CTRL | Qt::Key_J), ".uno:JustifyPara");
    toggle("format_bullets", i18n("&Bullets"), "format-list-unordered", QKeySequence(), ".uno:DefaultBullet");
    toggle("format_numbering", i18n("&Numbering"), "format-list-ordered", QKeySequence(), ".uno:DefaultNumbering");
    command("format_indent_more", i18n("Increase Indent"), "format-indent-more", QKeySequence(), ".uno:IncrementIndent");
    command("format_indent_less", i18n("Decrease Indent"), "format-indent-less", QKeySequence(), ".uno:DecrementIndent");
    command("format_space_more", i18n("More Space Between Paragraphs"), "format-add-node", QKeySequence(), ".uno:ParaspaceIncrease");
    command("format_space_less", i18n("Less Space Between Paragraphs"), "format-remove-node", QKeySequence(), ".uno:ParaspaceDecrease");
    command("format_clear", i18n("Clear &Direct Formatting"), "edit-clear", QKeySequence(Qt::CTRL | Qt::Key_M), ".uno:ResetAttributes");

    addAction(QStringLiteral("insert_table"), i18n("&Table…"), QStringLiteral("insert-table"),
              QKeySequence(Qt::CTRL | Qt::Key_F12), [this] { insertTable(); });
    addAction(QStringLiteral("insert_image"), i18n("&Image…"), QStringLiteral("insert-image"),
              QKeySequence(), [this] { insertImage(); });
    command("insert_page_break", i18n("&Page Break"), "insert-page-break", QKeySequence(Qt::CTRL | Qt::Key_Return), ".uno:InsertPagebreak");

    // Page: headers, footers and page numbers.
    using HeaderFooter::Area;
    QAction *header = addAction(QStringLiteral("page_header"), i18n("&Header"), QString(), QKeySequence(), [] {});
    header->setCheckable(true);
    header->setToolTip(i18n("Text at the top of every page"));
    connect(header, &QAction::triggered, this, [this](bool on) { setHeaderFooter(Area::Header, on); });
    QAction *footer = addAction(QStringLiteral("page_footer"), i18n("&Footer"), QString(), QKeySequence(), [] {});
    footer->setCheckable(true);
    footer->setToolTip(i18n("Text at the bottom of every page"));
    connect(footer, &QAction::triggered, this, [this](bool on) { setHeaderFooter(Area::Footer, on); });
    QAction *first = addAction(QStringLiteral("page_first_different"), i18n("&Title Page (No Header or Footer on Page 1)"),
                               QString(), QKeySequence(), [] {});
    first->setCheckable(true);
    first->setToolTip(i18n("Page 1 gets no header, footer or page number"));
    connect(first, &QAction::triggered, this, &MainWindow::setDifferentFirstPage);
    addAction(QStringLiteral("page_numbers"), i18n("Page &Numbers…"), QStringLiteral("format-list-ordered"),
              QKeySequence(), [this] { showPageNumbers(); });
    addAction(QStringLiteral("page_edit_header"), i18n("Go to H&eader"), QStringLiteral("go-top"), QKeySequence(),
              [this] { HeaderFooter::edit(m_doc.get(), Area::Header); m_view->setFocus(); });
    addAction(QStringLiteral("page_edit_footer"), i18n("Go to F&ooter"), QStringLiteral("go-bottom"), QKeySequence(),
              [this] { HeaderFooter::edit(m_doc.get(), Area::Footer); m_view->setFocus(); });
    addAction(QStringLiteral("page_back_to_text"), i18n("&Back to Text"), QStringLiteral("go-jump"), QKeySequence(), [this] {
        // From a header, a footer, or a footnote or endnote.
        if (Notes::cursorInNote(m_doc.get()))
            Notes::backToReference(m_doc.get());
        else
            HeaderFooter::backToText(m_doc.get());
        m_view->setFocus();
    });
    addAction(QStringLiteral("insert_page_number"), i18n("Page N&umber"), QString(), QKeySequence(), [this] {
        if (m_doc)
            HeaderFooter::insertPageNumber(m_doc.get(), HeaderFooter::NumberFormat::Number);
        m_view->setFocus();
    })->setToolTip(i18n("The number of the page it's on (use it in a header or footer)"));
    command("insert_page_count", i18n("Page &Count"), "", QKeySequence(), ".uno:InsertPageCountField")
        ->setToolTip(i18n("How many pages the document has"));

    // Footnotes and endnotes. Inserting one puts the cursor in its text; Back to Text returns.
    addAction(QStringLiteral("insert_footnote"), i18n("&Footnote"), QStringLiteral("insert-footnote"),
              QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_F), [this] { insertNote(Notes::Kind::Footnote); })
        ->setToolTip(i18n("A numbered note at the bottom of the page"));
    addAction(QStringLiteral("insert_endnote"), i18n("&Endnote"), QStringLiteral("insert-endnote"),
              QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_D), [this] { insertNote(Notes::Kind::Endnote); })
        ->setToolTip(i18n("A numbered note at the end of the document"));
    addAction(QStringLiteral("insert_note_dialog"), i18n("Footnote or E&ndnote…"), QString(), QKeySequence(),
              [this] { showNoteDialog(); })
        ->setToolTip(i18n("Choose the kind of note and its mark (such as * or †)"));
    addAction(QStringLiteral("notes_toggle"), i18n("Go to Note / Back to Reference"), QStringLiteral("go-jump"), QKeySequence(),
              [this] { Notes::toggleNoteAndReference(m_doc.get()); m_view->setFocus(); })
        ->setToolTip(i18n("Between a note's mark in the text and the note itself"));
    addAction(QStringLiteral("notes_next"), i18n("Ne&xt Note"), QStringLiteral("go-down"), QKeySequence(),
              [this] { Notes::goToNext(m_doc.get()); m_view->setFocus(); });
    addAction(QStringLiteral("notes_previous"), i18n("Pre&vious Note"), QStringLiteral("go-up"), QKeySequence(),
              [this] { Notes::goToPrevious(m_doc.get()); m_view->setFocus(); });

    m_tableActions = {
        command("table_insert_row_above", i18n("Insert Row Above"), "edit-table-insert-row-above", QKeySequence(), ".uno:InsertRowsBefore"),
        command("table_insert_row_below", i18n("Insert Row Below"), "edit-table-insert-row-below", QKeySequence(), ".uno:InsertRowsAfter"),
        command("table_insert_column_left", i18n("Insert Column Left"), "edit-table-insert-column-left", QKeySequence(), ".uno:InsertColumnsBefore"),
        command("table_insert_column_right", i18n("Insert Column Right"), "edit-table-insert-column-right", QKeySequence(), ".uno:InsertColumnsAfter"),
        command("table_delete_rows", i18n("Delete Rows"), "edit-table-delete-row", QKeySequence(), ".uno:DeleteRows"),
        command("table_delete_columns", i18n("Delete Columns"), "edit-table-delete-column", QKeySequence(), ".uno:DeleteColumns"),
        command("table_merge_cells", i18n("Merge Cells"), "edit-table-cell-merge", QKeySequence(), ".uno:MergeCells"),
        command("table_delete", i18n("Delete Table"), "edit-table-delete", QKeySequence(), ".uno:DeleteTable"),
    };
    for (QAction *a : std::as_const(m_tableActions))
        a->setVisible(false);

    toggle("tools_spell_auto", i18n("Check Spelling as You &Type"), "tools-check-spelling",
           QKeySequence(), ".uno:SpellOnline");
    addAction(QStringLiteral("tools_thesaurus"), i18n("&Thesaurus"), QStringLiteral("accessories-dictionary"),
              QKeySequence(Qt::SHIFT | Qt::Key_F7), [this] { showThesaurus(); });
#ifdef HAVE_WEBENGINE
    addAction(QStringLiteral("tools_send_to_claude"), i18n("Send Selection to &Claude"), QStringLiteral("document-send"),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_J), [this] { sendSelectionToClaude(); });
#endif
    addAction(QStringLiteral("tools_writing_settings"), i18n("&Writing Tools Settings…"), QStringLiteral("configure"),
              QKeySequence(), [this] { showWritingToolsSettings(); });

    QAction *dividers = addAction(QStringLiteral("view_divider_tabs"), i18n("Show &Divider Tabs"), QStringLiteral("tab-new"),
                                  QKeySequence(), [] {});
    dividers->setCheckable(true);
    dividers->setChecked(true);
    connect(dividers, &QAction::toggled, this, [this](bool on) {
        m_outline->tabBar()->setVisible(on);
        if (on)
            m_outline->scheduleRefresh(100);
    });
    auto *themes = new QActionGroup(this);
    for (Theme::Id id : Theme::all()) {
        QAction *a = addAction(QStringLiteral("theme_") + Theme::key(id), Theme::name(id), QString(), QKeySequence(),
                               [id] { Theme::instance().apply(id); });
        a->setCheckable(true);
        a->setData(int(id));
        themes->addAction(a);
    }
#ifndef HAVE_KF6
    addAction(QStringLiteral("options_configure_keybinding"), i18n("Configure Keyboard &Shortcuts…"),
              QStringLiteral("configure-shortcuts"), QKeySequence(), [this] { ShortcutsDialog(m_actions, this).exec(); });
#endif

    setupReviewActions();

    QAction *smooth = addAction(QStringLiteral("view_smooth_typing"), i18n("Smooth &Typing"), QString(),
                                QKeySequence(), [] {});
    smooth->setCheckable(true);
    smooth->setToolTip(i18n("The cursor glides as you type and new letters slide in behind it"));
    smooth->setChecked(QSettings().value(QStringLiteral("Editing/smoothTyping"), true).toBool());
    m_view->setSmoothTyping(smooth->isChecked());
    connect(smooth, &QAction::toggled, this, [this](bool on) {
        m_view->setSmoothTyping(on);
        QSettings().setValue(QStringLiteral("Editing/smoothTyping"), on);
    });

    auto *toolbarStyles = new QActionGroup(this);
    for (bool ribbon : {false, true}) {
        QAction *a = addAction(ribbon ? QStringLiteral("view_toolbar_ribbon") : QStringLiteral("view_toolbar_classic"),
                               ribbon ? i18n("&Ribbon") : i18n("&Classic SmartIcons"), QString(), QKeySequence(),
                               [this, ribbon] { setToolbarStyle(ribbon); });
        a->setCheckable(true);
        a->setToolTip(ribbon ? i18n("Tabs of labeled buttons grouped by task")
                             : i18n("One compact row of small icons, like Word Pro"));
        toolbarStyles->addAction(a);
    }

    QAction *focus = addAction(QStringLiteral("view_focus_mode"), i18n("&Focus Mode"), QStringLiteral("view-fullscreen"),
                               QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F), [] {});
    focus->setCheckable(true);
    connect(focus, &QAction::toggled, this, &MainWindow::setFocusMode);
    // Esc leaves focus mode (the shortcut only exists while it's on, so Esc still reaches the document otherwise).
    auto *leaveFocus = new QAction(this);
    leaveFocus->setShortcut(Qt::Key_Escape);
    leaveFocus->setEnabled(false);
    QWidget::addAction(leaveFocus);
    connect(leaveFocus, &QAction::triggered, focus, [focus] { focus->setChecked(false); });
    connect(focus, &QAction::toggled, leaveFocus, &QAction::setEnabled);
}

void MainWindow::setupReviewActions()
{
    QAction *comment = addAction(QStringLiteral("review_comment"), i18n("&Comment"), QStringLiteral("edit-comment"),
                                 QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_C), [this] {
        // Writing one needs the strip.
        m_actions.value(QStringLiteral("view_show_review"))->setChecked(true);
        m_review->startComment();
    });
    comment->setToolTip(i18n("Comment on the selected text"));
    m_unoActions.insert(QStringLiteral(".uno:InsertAnnotation"), comment); // disabled where comments can't go
    addAction(QStringLiteral("review_comment_next"), i18n("Ne&xt Comment"), QStringLiteral("go-down"), QKeySequence(),
              [this] { m_actions.value(QStringLiteral("view_show_review"))->setChecked(true); m_review->stepComment(true); });
    addAction(QStringLiteral("review_comment_previous"), i18n("Pre&vious Comment"), QStringLiteral("go-up"), QKeySequence(),
              [this] { m_actions.value(QStringLiteral("view_show_review"))->setChecked(true); m_review->stepComment(false); });
    addAction(QStringLiteral("review_comments_delete"), i18n("&Delete All Comments"), QStringLiteral("delete-comment"), QKeySequence(),
              [this] {
        m_review->cancelDraft();
        Review::deleteAllComments(m_doc.get());
        statusBar()->showMessage(i18n("All comments deleted. Undo brings them back."), 5000);
        m_view->setFocus();
    });

    QAction *track = addAction(QStringLiteral("review_track"), i18n("&Track Changes"), QStringLiteral("document-edit"),
                               QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E), [] {});
    track->setCheckable(true);
    track->setToolTip(i18n("Mark everything you add, delete or format from now on"));
    connect(track, &QAction::triggered, this, [this](bool on) { Review::setTracking(m_doc.get(), on); });
    m_unoActions.insert(QStringLiteral(".uno:TrackChanges"), track); // follows the document's own setting
    QAction *marks = addAction(QStringLiteral("review_show_marks"), i18n("&Show Changes in Text"), QStringLiteral("view-visible"),
                               QKeySequence(), [] {});
    marks->setCheckable(true);
    marks->setChecked(true);
    marks->setToolTip(i18n("Off shows the text as it would be with every change accepted"));
    connect(marks, &QAction::triggered, this, [this](bool on) { Review::setChangesShown(m_doc.get(), on); });
    m_unoActions.insert(QStringLiteral(".uno:ShowTrackedChanges"), marks);
    addAction(QStringLiteral("review_change_next"), i18n("&Next Change"), QStringLiteral("go-next"), QKeySequence(),
              [this] { m_review->stepChange(true); });
    addAction(QStringLiteral("review_change_previous"), i18n("&Previous Change"), QStringLiteral("go-previous"), QKeySequence(),
              [this] { m_review->stepChange(false); });
    addAction(QStringLiteral("review_accept"), i18n("&Accept Change"), QStringLiteral("dialog-ok-apply"), QKeySequence(),
              [this] { decideChange(true); });
    addAction(QStringLiteral("review_reject"), i18n("&Reject Change"), QStringLiteral("dialog-cancel"), QKeySequence(),
              [this] { decideChange(false); });
    addAction(QStringLiteral("review_accept_all"), i18n("Accept A&ll Changes"), QStringLiteral("dialog-ok"), QKeySequence(),
              [this] { decideAllChanges(true); });
    addAction(QStringLiteral("review_reject_all"), i18n("Re&ject All Changes"), QStringLiteral("edit-clear-all"), QKeySequence(),
              [this] { decideAllChanges(false); });
    addAction(QStringLiteral("review_author"), i18n("&Your Name…"), QStringLiteral("user-identity"), QKeySequence(),
              [this] { chooseAuthorName(); });

    QAction *show = addAction(QStringLiteral("view_show_review"), i18n("Show Co&mments and Changes"), QStringLiteral("view-list-details"),
                              QKeySequence(), [] {});
    show->setCheckable(true);
    show->setToolTip(i18n("The strip beside the page with a card for each comment and change"));
    show->setChecked(QSettings().value(QStringLiteral("Review/showMargin"), true).toBool());
    m_review->setShown(show->isChecked());
    connect(show, &QAction::toggled, this, [this](bool on) {
        m_review->setShown(on);
        QSettings().setValue(QStringLiteral("Review/showMargin"), on);
    });
    connect(m_review, &ReviewMargin::countsChanged, this, &MainWindow::updateReviewActions);
    updateReviewActions();
}

void MainWindow::updateReviewActions()
{
    for (const char *name : {"review_comment_next", "review_comment_previous", "review_comments_delete"})
        m_actions.value(QLatin1String(name))->setEnabled(m_review->commentCount() > 0);
    for (const char *name : {"review_change_next", "review_change_previous", "review_accept", "review_reject",
                             "review_accept_all", "review_reject_all"})
        m_actions.value(QLatin1String(name))->setEnabled(m_review->changeCount() > 0);
}

void MainWindow::decideChange(bool accept)
{
    if (!m_doc)
        return;
    m_review->commitDraft();
    m_doc->uno(accept ? QByteArrayLiteral(".uno:AcceptTrackedChangeToNext") : QByteArrayLiteral(".uno:RejectTrackedChangeToNext"), {}, true);
    m_view->setFocus();
}

void MainWindow::decideAllChanges(bool accept)
{
    if (!m_doc)
        return;
    m_review->commitDraft();
    m_doc->uno(accept ? QByteArrayLiteral(".uno:AcceptAllTrackedChanges") : QByteArrayLiteral(".uno:RejectAllTrackedChanges"), {}, true);
    statusBar()->showMessage(accept ? i18n("All changes accepted. Undo brings the marks back.")
                                    : i18n("All changes rejected. Undo brings them back."), 5000);
    m_view->setFocus();
}

void MainWindow::chooseAuthorName()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, i18n("Your Name"),
                                               i18n("The name on your comments and tracked changes.\n"
                                                    "It is saved in the documents you write them in."),
                                               QLineEdit::Normal, Review::authorName(), &ok);
    if (!ok)
        return;
    Review::setAuthorName(name);
    for (QWidget *w : QApplication::topLevelWidgets()) {
        auto *window = qobject_cast<MainWindow *>(w);
        if (window && window->m_doc)
            window->m_doc->setAuthor(Review::authorName());
    }
}

void MainWindow::applyTheme()
{
    const Theme &theme = Theme::instance();
    if (QAction *a = m_actions.value(QStringLiteral("theme_") + Theme::key(theme.current())))
        a->setChecked(true);
    m_view->setWorkspaceBrush(theme.workspace(devicePixelRatioF()));
    const QColor tab = theme.dividerColor();
    if (theme.current() == Theme::System) {
        m_outline->tabBar()->setStyleSheet(QString());
    } else {
        // Divider tabs look like the colored index tabs of a ring binder.
        const bool dark = tab.lightness() < 110;
        m_outline->tabBar()->setStyleSheet(
            QStringLiteral("QTabBar::tab { background: %1; color: %4; border: 1px solid %2; border-bottom: none;"
                           " border-top-left-radius: 5px; border-top-right-radius: 5px; padding: 3px 12px; margin-right: 2px; }"
                           "QTabBar::tab:selected { background: %3; }"
                           "QTabBar::tab:!selected { margin-top: 2px; }")
                .arg(tab.name(), (dark ? tab.lighter(140) : tab.darker(135)).name(),
                     (dark ? tab.lighter(125) : tab.lighter(112)).name(), dark ? QStringLiteral("#e2e2e2") : QStringLiteral("#1e1c10")));
    }
    if (m_doc && LokEngine::instance().darkPages() != theme.darkPage())
        m_doc->setDarkPage(theme.darkPage()); // engine-wide: the other windows only need new tiles
    // The engine repaints after the scheme change; drop our tiles once it has.
    QTimer::singleShot(150, m_view, &DocumentView::refreshTiles);
}

void MainWindow::setupStatusBar()
{
    // Word Pro's clickable status bar: style, font and size pickers, then the page.
    m_stylePicker = new PickerButton(i18n("Style"), this);
    m_stylePicker->setToolTip(i18n("Paragraph style"));
    m_stylePicker->setItemsProvider([this] { return LokCommands::paragraphStyles(m_doc.get()); });
    connect(m_stylePicker, &PickerButton::picked, this, [this](const QString &s) {
        LokCommands::setParagraphStyle(m_doc.get(), s);
        m_view->setFocus();
    });

    m_fontPicker = new PickerButton(i18n("Font"), this);
    m_fontPicker->setToolTip(i18n("Font"));
    m_fontPicker->setRecentCount(5);
    m_fontPicker->setItemsProvider([this] { return LokCommands::fontNames(m_doc.get()); });
    connect(m_fontPicker, &PickerButton::picked, this, [this](const QString &f) {
        LokCommands::setFont(m_doc.get(), f);
        m_view->setFocus();
    });

    m_sizePicker = new PickerButton(i18n("Size"), this);
    m_sizePicker->setToolTip(i18n("Font size (type any size and press Enter)"));
    m_sizePicker->setAcceptsFreeText(true);
    m_sizePicker->setItemsProvider([] {
        return QStringList{QStringLiteral("8"), QStringLiteral("9"), QStringLiteral("10"), QStringLiteral("10.5"),
                           QStringLiteral("11"), QStringLiteral("12"), QStringLiteral("14"), QStringLiteral("16"),
                           QStringLiteral("18"), QStringLiteral("20"), QStringLiteral("24"), QStringLiteral("28"),
                           QStringLiteral("32"), QStringLiteral("36"), QStringLiteral("48"), QStringLiteral("72")};
    });
    connect(m_sizePicker, &PickerButton::picked, this, [this](const QString &s) {
        bool ok = false;
        const double pt = QString(s).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
        if (ok)
            LokCommands::setFontSize(m_doc.get(), pt);
        m_view->setFocus();
    });

    m_pagePicker = new PickerButton(i18n("Page"), this);
    m_pagePicker->setToolTip(i18n("Go to page"));
    m_pagePicker->setItemsProvider([this] {
        QStringList pages;
        const int count = m_doc ? m_doc->pageRects().size() : 0;
        for (int i = 1; i <= count; ++i)
            pages << i18n("Page %1", i);
        return pages;
    });
    connect(m_pagePicker, &PickerButton::picked, this, [this](const QString &s) {
        static const QRegularExpression number(QStringLiteral("(\\d+)"));
        const auto m = number.match(s);
        if (m.hasMatch())
            goToPage(m.captured(1).toInt());
    });

    m_wordsLabel = new QLabel(this);
    m_trackingLabel = new QLabel(i18n("Tracking changes"), this);
    m_trackingLabel->setObjectName(QStringLiteral("trackingLabel"));
    m_trackingLabel->setContentsMargins(6, 0, 6, 0);
    m_trackingLabel->setToolTip(i18n("What you add, delete or format is being marked (Review > Track Changes)"));
    m_trackingLabel->hide();
    m_zoomLabel = new QLabel(this);
    m_zoomLabel->setMinimumWidth(QFontMetrics(m_zoomLabel->font()).horizontalAdvance(QStringLiteral("600%")) + 6);
    m_zoomLabel->setAlignment(Qt::AlignCenter);

    statusBar()->addWidget(m_stylePicker);
    statusBar()->addWidget(m_fontPicker);
    statusBar()->addWidget(m_sizePicker);
    statusBar()->addWidget(m_pagePicker);
    statusBar()->addWidget(m_wordsLabel, 1);

    auto *zoomOut = new QToolButton(this);
    zoomOut->setDefaultAction(m_actions.value(QStringLiteral("view_zoom_out")));
    zoomOut->setAutoRaise(true);
    auto *zoomIn = new QToolButton(this);
    zoomIn->setDefaultAction(m_actions.value(QStringLiteral("view_zoom_in")));
    zoomIn->setAutoRaise(true);
    // The slider works on a log scale so 50%, 100% and 200% sit evenly apart.
    m_zoomSlider = new QSlider(Qt::Horizontal, this);
    m_zoomSlider->setRange(-139, 179); // ln(0.25)*100 .. ln(6)*100
    m_zoomSlider->setValue(0);
    m_zoomSlider->setFixedWidth(120);
    m_zoomSlider->setToolTip(i18n("Zoom"));
    connect(m_zoomSlider, &QSlider::valueChanged, this, [this](int v) { m_view->setZoom(std::exp(v / 100.0)); });
    m_grammarLabel = new QLabel(this);
    m_grammarLabel->setContentsMargins(6, 0, 6, 0);
    statusBar()->addPermanentWidget(m_trackingLabel);
    statusBar()->addPermanentWidget(m_grammarLabel);
    connect(&LanguageToolServer::instance(), &LanguageToolServer::statusChanged, this, &MainWindow::updateGrammarStatus);
    updateGrammarStatus();
    statusBar()->addPermanentWidget(zoomOut);
    statusBar()->addPermanentWidget(m_zoomSlider);
    statusBar()->addPermanentWidget(zoomIn);
    statusBar()->addPermanentWidget(m_zoomLabel);

    const auto showZoom = [this](double zoom) {
        m_zoomLabel->setText(i18n("%1%", qRound(zoom * 100)));
        const QSignalBlocker block(m_zoomSlider);
        m_zoomSlider->setValue(qRound(std::log(zoom) * 100));
    };
    connect(m_view, &DocumentView::zoomChanged, this, showZoom);
    showZoom(m_view->zoom());
}

bool MainWindow::load(const QString &path)
{
    // A lock file means the document is open elsewhere, or was left behind by a crash.
    // LibreOffice would quietly open it read-only, so ask first.
    bool readOnly = false;
    if (!path.isEmpty()) {
        if (const auto lock = documentLock(path)) {
            QMessageBox box(QMessageBox::Question, i18n("Document Is Locked"),
                            i18n("%1 is marked as open by %2 since %3.", QFileInfo(path).fileName(),
                                 lock->host.isEmpty() ? lock->user : lock->user + QStringLiteral(" @ ") + lock->host,
                                 lock->since),
                            QMessageBox::NoButton, this);
            box.setInformativeText(i18n("It may be open in LibreOffice or another copy of Penwright, or the lock "
                                        "was left behind when a program closed unexpectedly."));
            QPushButton *edit = box.addButton(i18n("Open for Editing"), QMessageBox::AcceptRole);
            QPushButton *view = box.addButton(i18n("Open Read-Only"), QMessageBox::ActionRole);
            box.addButton(QMessageBox::Cancel);
            box.setDefaultButton(view);
            box.exec();
            if (box.clickedButton() == edit)
                removeDocumentLock(path);
            else if (box.clickedButton() == view)
                readOnly = true;
            else
                return false;
        }
    }

    QString error;
    auto doc = LokDocument::open(path, &error);
    if (!doc) {
        QMessageBox::warning(this, i18n("Could Not Open"),
                             i18n("Could not open %1.\n\n%2", QFileInfo(path).fileName(), error));
        return false;
    }

    m_view->setDocument(nullptr);
    m_infoBox->setDocument(nullptr);
    m_outline->setDocument(nullptr);
    m_logos->setDocument(nullptr);
    m_findBar->setDocument(nullptr);
    m_review->setDocument(nullptr);
    m_doc = std::move(doc);
    m_view->setDocument(m_doc.get());
    connect(m_doc.get(), &LokDocument::stateChanged, this, &MainWindow::onStateChanged);
    connect(m_doc.get(), &LokDocument::contextMenuRequested, this, &MainWindow::showContextMenu);
    connect(m_doc.get(), &LokDocument::hyperlinkClicked, this, [](const QString &url) {
        QDesktopServices::openUrl(QUrl(url));
    });

    // Old or foreign formats (.lwp, .doc, ...) open fine but are saved as new files.
    m_path = saveFormatFor(path).isEmpty() ? QString() : QFileInfo(path).absoluteFilePath();
    m_modified = false;
    m_wordsLabel->clear();
    m_stylePicker->setCurrent(QString());
    m_fontPicker->setCurrent(QString());
    m_sizePicker->setCurrent(QString());
    m_pagePicker->setCurrent(QString());
    setTableContext(false);
    m_infoBox->setDocument(m_doc.get());
    m_outline->setDocument(m_doc.get());
    m_logos->setDocument(m_doc.get());
    m_findBar->setDocument(m_doc.get());
    m_review->setDocument(m_doc.get());
    m_trackingLabel->hide();
    m_actions.value(QStringLiteral("review_track"))->setChecked(false);
    m_actions.value(QStringLiteral("review_show_marks"))->setChecked(true);
    updateReviewActions();
    setProperty("sourcePath", path.isEmpty() ? QString() : QFileInfo(path).absoluteFilePath());
    setProperty("readOnly", readOnly);
    if (readOnly)
        m_path.clear(); // Save goes through Save As, to a new file
    updateTitle();
    m_view->setFocus();
    return true;
}

bool MainWindow::isPristine() const
{
    return !m_doc || (m_path.isEmpty() && property("sourcePath").toString().isEmpty() && !m_modified);
}

void MainWindow::updateTitle()
{
    QString name;
    const QString source = property("sourcePath").toString();
    if (!m_path.isEmpty())
        name = QFileInfo(m_path).fileName();
    else if (!source.isEmpty())
        name = QFileInfo(source).fileName();
    else
        name = i18n("Untitled");
    if (property("readOnly").toBool())
        name = i18n("%1 (read-only)", name);
#ifdef HAVE_KF6
    setCaption(name, m_modified);
#else
    setWindowTitle(name + QStringLiteral("[*] — Penwright"));
    setWindowModified(m_modified);
#endif
}

void MainWindow::onStateChanged(const QString &command, const QString &value)
{
    if (command == QLatin1String(".uno:ModifiedStatus")) {
        m_modified = value == QLatin1String("true");
        updateTitle();
    } else if (command == QLatin1String(".uno:StatePageNumber")) {
        m_pagePicker->setCurrent(value);
    } else if (command == QLatin1String(".uno:StateWordCount")) {
        m_wordsLabel->setText(value);
    } else if (command == QLatin1String(".uno:StyleApply")) {
        m_stylePicker->setCurrent(value);
    } else if (command == QLatin1String(".uno:CharFontName")) {
        m_fontPicker->setCurrent(value);
    } else if (command == QLatin1String(".uno:FontHeight")) {
        m_sizePicker->setCurrent(value == QLatin1String("0") ? QString() : value + QStringLiteral(" pt"));
    }

    if (command == QLatin1String(".uno:TrackChanges"))
        m_trackingLabel->setVisible(value == QLatin1String("true"));

    if (QAction *action = m_unoActions.value(command)) {
        if (value == QLatin1String("disabled")) {
            action->setEnabled(false);
        } else {
            action->setEnabled(true);
            if (action->isCheckable() && (value == QLatin1String("true") || value == QLatin1String("false")))
                action->setChecked(value == QLatin1String("true"));
        }
    }
    if (command == QLatin1String(".uno:InsertPageHeader") || command == QLatin1String(".uno:InsertPageFooter")
        || command == QLatin1String(".uno:PageStyleName") || command == QLatin1String(".uno:InsertFootnote")
        || command == QLatin1String(".uno:StatePageNumber") || command == QLatin1String(".uno:StyleApply"))
        updateHeaderFooterActions();
    // SmartIcons: the table tools appear while the cursor is in a table.
    if (command == QLatin1String(".uno:InsertRowsAfter"))
        setTableContext(value != QLatin1String("disabled") && !value.isEmpty());
}

void MainWindow::setTableContext(bool inTable)
{
    if (m_inTable == inTable && m_tableActions.first()->isVisible() == inTable)
        return;
    m_inTable = inTable;
    for (QAction *a : std::as_const(m_tableActions))
        a->setVisible(inTable);
    if (m_infoBox)
        m_infoBox->showTableTab(inTable);
    if (m_ribbon)
        m_ribbon->showTableTab(inTable);
}

void MainWindow::insertTable()
{
    if (!m_doc)
        return;
    bool ok = false;
    const QString size = QInputDialog::getText(this, i18n("Insert Table"), i18n("Columns × rows:"),
                                               QLineEdit::Normal, QStringLiteral("3 × 3"), &ok);
    if (!ok)
        return;
    static const QRegularExpression dims(QStringLiteral("(\\d+)\\D+(\\d+)"));
    const auto m = dims.match(size);
    const int cols = m.hasMatch() ? qBound(1, m.captured(1).toInt(), 64) : 3;
    const int rows = m.hasMatch() ? qBound(1, m.captured(2).toInt(), 999) : 3;
    m_doc->uno(".uno:InsertTable", UnoArgs::build({UnoArgs::longValue(QStringLiteral("Columns"), cols),
                                                   UnoArgs::longValue(QStringLiteral("Rows"), rows)}));
    m_view->setFocus();
}

void MainWindow::updateHeaderFooterActions()
{
    if (!m_doc)
        return;
    using HeaderFooter::Area;
    // Reports from the steps of our own change can arrive late and out of date; skip them.
    const bool settled = !m_firstPageChanged.isValid() || m_firstPageChanged.hasExpired(1500);
    if (settled && currentPage() == 1 && !m_doc->state(QStringLiteral(".uno:PageStyleName")).isEmpty())
        m_firstPageDifferent = HeaderFooter::onFirstPageStyle(m_doc.get());
    m_actions.value(QStringLiteral("page_header"))->setChecked(HeaderFooter::isOn(m_doc.get(), Area::Header));
    m_actions.value(QStringLiteral("page_footer"))->setChecked(HeaderFooter::isOn(m_doc.get(), Area::Footer));
    m_actions.value(QStringLiteral("page_first_different"))->setChecked(m_firstPageDifferent);
    const bool inNote = Notes::cursorInNote(m_doc.get());
    m_actions.value(QStringLiteral("page_back_to_text"))->setEnabled(inNote || HeaderFooter::cursorInHeaderFooter(m_doc.get()));
    const bool canInsertNote = Notes::canInsert(m_doc.get());
    for (const char *name : {"insert_footnote", "insert_endnote", "insert_note_dialog"})
        m_actions.value(QLatin1String(name))->setEnabled(canInsertNote);
    m_actions.value(QStringLiteral("notes_toggle"))->setText(inNote ? i18n("Back to &Reference") : i18n("Go to N&ote"));
}

void MainWindow::insertNote(Notes::Kind kind, const QString &mark)
{
    if (!m_doc)
        return;
    if (!Notes::canInsert(m_doc.get())) {
        statusBar()->showMessage(i18n("Notes can't go in a header, a footer or another note."), 4000);
        return;
    }
    Notes::insert(m_doc.get(), kind, mark);
    m_view->setFocus();
}

void MainWindow::showNoteDialog()
{
    if (!m_doc)
        return;
    NoteDialog dialog(this);
    if (dialog.exec() == QDialog::Accepted)
        insertNote(dialog.kind(), dialog.mark());
}

void MainWindow::setHeaderFooter(HeaderFooter::Area area, bool on)
{
    if (!m_doc)
        return;
    using HeaderFooter::Area;
    if (on) {
        HeaderFooter::edit(m_doc.get(), area); // turns it on and puts the cursor in it
    } else {
        const bool header = area == Area::Header;
        const auto answer = QMessageBox::question(
            this, header ? i18n("Remove Header") : i18n("Remove Footer"),
            header ? i18n("Remove the header and everything in it from every page?")
                   : i18n("Remove the footer and everything in it (page numbers too) from every page?"),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer == QMessageBox::Yes) {
            HeaderFooter::backToText(m_doc.get());
            HeaderFooter::setOn(m_doc.get(), area, false);
        }
    }
    updateHeaderFooterActions();
    m_view->setFocus();
}

void MainWindow::setDifferentFirstPage(bool on)
{
    if (!m_doc)
        return;
    HeaderFooter::setDifferentFirstPage(m_doc.get(), on);
    m_firstPageDifferent = on;
    m_firstPageChanged.start();
    updateHeaderFooterActions();
    m_view->setFocus();
}

void MainWindow::showPageNumbers()
{
    if (!m_doc)
        return;
    PageNumberDialog dialog(this);
    dialog.setSkipFirstPage(m_firstPageDifferent);
    if (dialog.exec() != QDialog::Accepted)
        return;
    // Work with a normal page 1: in a one-page document the title page has no header or
    // footer to put the number in. (Each step puts the cursor back where it was.)
    if (m_firstPageDifferent)
        HeaderFooter::setDifferentFirstPage(m_doc.get(), false);
    HeaderFooter::addPageNumbers(m_doc.get(), dialog.area(), dialog.alignment(), dialog.format());
    if (dialog.skipFirstPage())
        HeaderFooter::setDifferentFirstPage(m_doc.get(), true);
    m_firstPageDifferent = dialog.skipFirstPage();
    m_firstPageChanged.start();
    updateHeaderFooterActions();
    m_view->setFocus();
}

void MainWindow::insertImage()
{
    if (!m_doc)
        return;
    const QString path = QFileDialog::getOpenFileName(this, i18n("Insert Image"),
                                                      QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
                                                      i18n("Images (*.png *.jpg *.jpeg *.gif *.bmp *.svg *.webp *.tif *.tiff)"));
    if (path.isEmpty())
        return;
    m_doc->uno(".uno:InsertGraphic", UnoArgs::build({UnoArgs::string(QStringLiteral("FileName"),
                                                                     QUrl::fromLocalFile(path).toString())}));
    m_view->setFocus();
}

void MainWindow::goToPage(int page)
{
    if (!m_doc)
        return;
    const QVector<QRect> pages = m_doc->pageRects();
    if (page < 1 || page > pages.size())
        return;
    m_view->scrollToTwips(pages.at(page - 1).topLeft());
    m_view->setFocus();
}

void MainWindow::setFocusMode(bool on)
{
    if (on == m_focus.active)
        return;
    if (on) {
        m_focus.active = true;
        m_focus.menuBar = menuBar()->isVisible();
        m_focus.statusBar = statusBar()->isVisible();
        m_focus.tabs = m_outline->tabBar()->isVisible();
        m_focus.maximized = isMaximized();
        m_focus.visible.clear();
        for (QWidget *w : findChildren<QToolBar *>())
            m_focus.visible.insert(w, w->isVisible());
        for (QWidget *w : findChildren<QDockWidget *>())
            m_focus.visible.insert(w, w->isVisible());
        for (auto it = m_focus.visible.cbegin(); it != m_focus.visible.cend(); ++it)
            it.key()->hide();
        menuBar()->hide();
        statusBar()->hide();
        m_outline->tabBar()->hide();
        showFullScreen();
        statusBar()->showMessage(QString());
    } else {
        m_focus.active = false;
        menuBar()->setVisible(m_focus.menuBar);
        statusBar()->setVisible(m_focus.statusBar);
        m_outline->tabBar()->setVisible(m_focus.tabs);
        for (auto it = m_focus.visible.cbegin(); it != m_focus.visible.cend(); ++it)
            it.key()->setVisible(it.value());
        if (m_focus.maximized)
            showMaximized();
        else
            showNormal();
    }
    m_view->setFocus();
}

void MainWindow::openPath(const QString &path)
{
    if (isPristine()) {
        load(path);
        return;
    }
    auto *window = new MainWindow;
    if (window->load(path)) {
        window->show();
        window->activateWindow();
    }
    else
        window->deleteLater();
}

void MainWindow::openInWindow(const QString &path)
{
    for (QWidget *w : QApplication::topLevelWidgets()) {
        auto *window = qobject_cast<MainWindow *>(w);
        if (window && window->isVisible() && window->isPristine()) {
            window->load(path);
            window->activateWindow();
            return;
        }
    }
    auto *window = new MainWindow;
    if (window->load(path)) {
        window->show();
        window->activateWindow();
    } else {
        window->deleteLater();
    }
}

void MainWindow::showConvertDialog(const QStringList &paths)
{
    // One converter for the app, not tied to a window, so closing a document doesn't stop a batch.
    static QPointer<ConvertDialog> dialog;
    if (!dialog) {
        dialog = new ConvertDialog;
        QObject::connect(dialog, &ConvertDialog::openRequested, dialog, &MainWindow::openInWindow);
    }
    dialog->addPaths(paths);
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void MainWindow::newDocument()
{
    auto *window = new MainWindow;
    if (window->load(QString())) {
        window->show();
        window->activateWindow();
    }
    else
        window->deleteLater();
}

void MainWindow::openDocument()
{
    const QString path = QFileDialog::getOpenFileName(this, i18n("Open Document"), documentsDir(), openFilters());
    if (!path.isEmpty())
        openPath(path);
}

bool MainWindow::writeTo(const QString &path, const QString &format, bool takeOwnership)
{
    if (!m_doc)
        return false;
    m_review->commitDraft(); // a comment still being typed belongs in the file too
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = m_doc->saveAs(path, format, takeOwnership, &error);
    QApplication::restoreOverrideCursor();
    if (!ok)
        QMessageBox::warning(this, i18n("Could Not Save"), i18n("Could not save %1.\n\n%2", path, error));
    return ok;
}

bool MainWindow::save()
{
    if (m_path.isEmpty())
        return saveAs();
    if (!writeTo(m_path, saveFormatFor(m_path), true))
        return false;
    m_modified = false;
    updateTitle();
    return true;
}

bool MainWindow::saveAs()
{
    const QString source = property("sourcePath").toString();
    QString suggested = !m_path.isEmpty() ? m_path
        : !source.isEmpty() ? QFileInfo(source).dir().filePath(QFileInfo(source).completeBaseName() + QStringLiteral(".odt"))
                            : documentsDir() + QStringLiteral("/") + i18n("Untitled") + QStringLiteral(".odt");

    QString filter = saveFormatFor(m_path) == QLatin1String("docx") ? DocxFilter : OdtFilter;
    QString path = QFileDialog::getSaveFileName(this, i18n("Save Document As"), suggested,
                                                QStringList{OdtFilter, DocxFilter, RtfFilter, TxtFilter}.join(QStringLiteral(";;")),
                                                &filter);
    if (path.isEmpty())
        return false;

    QString format = saveFormatFor(path);
    if (format.isEmpty()) {
        // No known extension typed: take it from the chosen filter.
        format = filter == DocxFilter ? QStringLiteral("docx")
            : filter == RtfFilter     ? QStringLiteral("rtf")
            : filter == TxtFilter     ? QStringLiteral("txt")
                                      : QStringLiteral("odt");
        path += QLatin1Char('.') + format;
    }
    if (!writeTo(path, format, true))
        return false;
    m_path = QFileInfo(path).absoluteFilePath();
    setProperty("sourcePath", m_path);
    m_modified = false;
    updateTitle();
    return true;
}

void MainWindow::exportPdf()
{
    const QString base = !m_path.isEmpty() ? m_path : property("sourcePath").toString();
    const QString suggested = base.isEmpty()
        ? documentsDir() + QStringLiteral("/") + i18n("Untitled") + QStringLiteral(".pdf")
        : QFileInfo(base).dir().filePath(QFileInfo(base).completeBaseName() + QStringLiteral(".pdf"));
    QString path = QFileDialog::getSaveFileName(this, i18n("Export as PDF"), suggested, i18n("PDF (*.pdf)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
        path += QStringLiteral(".pdf");
    writeTo(path, QStringLiteral("pdf"), false);
}

int MainWindow::currentPage() const
{
    // "Page 2 of 5" (the words depend on LibreOffice's language).
    static const QRegularExpression number(QStringLiteral("(\\d+)"));
    const auto m = number.match(m_doc ? m_doc->state(QStringLiteral(".uno:StatePageNumber")) : QString());
    return m.hasMatch() ? m.captured(1).toInt() : 1;
}

void MainWindow::print()
{
    if (!m_doc)
        return;
    DocumentPrinter pages;
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ready = pages.prepare(m_doc.get(), &error);
    QApplication::restoreOverrideCursor();
    if (!ready) {
        QMessageBox::warning(this, i18n("Could Not Print"), error);
        return;
    }
    QPrinter printer(QPrinter::HighResolution);
    printer.setDocName(windowTitle().remove(QStringLiteral("[*]")).section(QStringLiteral(" — "), 0, 0));
    pages.setUpPrinter(&printer);
    QPrintDialog dialog(&printer, this);
    dialog.setWindowTitle(i18n("Print"));
    dialog.setOption(QAbstractPrintDialog::PrintCurrentPage, true);
    dialog.setOption(QAbstractPrintDialog::PrintSelection, false);
    dialog.setMinMax(1, pages.pageCount());
    if (dialog.exec() != QDialog::Accepted)
        return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString printError;
    const bool ok = sendToPrinter(pages, &printer, currentPage(), &printError);
    QApplication::restoreOverrideCursor();
    if (!ok)
        QMessageBox::warning(this, i18n("Could Not Print"), printError);
}

bool MainWindow::sendToPrinter(const DocumentPrinter &pages, QPrinter *printer, int page, QString *error)
{
    // A printer gets the engine's own PDF through CUPS, real fonts and all. Printing to a
    // file, or a system without `lp`, draws the pages through Qt instead.
    bool usedLp = false;
    bool ok = pages.sendToPrinter(printer, page, &usedLp, error);
    if (!ok && !usedLp) {
        ok = pages.print(printer, page);
        if (!ok)
            *error = i18n("The printer could not be started.");
    }
    if (ok && printer->outputFormat() == QPrinter::PdfFormat)
        statusBar()->showMessage(i18n("Printed to %1.", printer->outputFileName()), 5000);
    else if (ok)
        statusBar()->showMessage(i18n("Sent to %1.", printer->printerName().isEmpty() ? i18n("the printer") : printer->printerName()), 5000);
    return ok;
}

void MainWindow::printPreview()
{
    if (!m_doc)
        return;
    DocumentPrinter pages;
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ready = pages.prepare(m_doc.get(), &error);
    QApplication::restoreOverrideCursor();
    if (!ready) {
        QMessageBox::warning(this, i18n("Could Not Preview"), error);
        return;
    }
    QPrinter printer(QPrinter::HighResolution);
    printer.setDocName(windowTitle().remove(QStringLiteral("[*]")).section(QStringLiteral(" — "), 0, 0));
    pages.setUpPrinter(&printer);
    const int current = currentPage();
    QPrintPreviewDialog preview(&printer, this);
    preview.setWindowTitle(i18n("Print Preview"));
    connect(&preview, &QPrintPreviewDialog::paintRequested, this, [this, &pages, current](QPrinter *p) {
        // The preview draws into a picture; its Print button asks again with the real printer.
        if (p->paintEngine() && p->paintEngine()->type() == QPaintEngine::Picture) {
            pages.print(p, current);
            return;
        }
        QString error;
        if (!sendToPrinter(pages, p, current, &error))
            QMessageBox::warning(this, i18n("Could Not Print"), error);
    });
    preview.resize(qMax(900, width() * 4 / 5), qMax(700, height() * 9 / 10));
    preview.exec();
}

void MainWindow::showFindReplace(bool replace)
{
    const QString selected = m_doc ? QString::fromUtf8(m_doc->selection("text/plain;charset=utf-8")) : QString();
    if (replace)
        m_findBar->showReplace(selected);
    else
        m_findBar->showFind(selected);
}

bool MainWindow::maybeSave()
{
    if (m_review->commitDraft())
        m_modified = true; // the engine's own report comes a moment later
    if (!m_doc || !m_modified)
        return true;
    const auto answer = QMessageBox::warning(this, i18n("Unsaved Changes"),
                                             i18n("Save changes to %1 before closing?",
                                                  m_path.isEmpty() ? i18n("Untitled") : QFileInfo(m_path).fileName()),
                                             QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                                             QMessageBox::Save);
    if (answer == QMessageBox::Save)
        return save();
    return answer == QMessageBox::Discard;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!maybeSave()) {
        event->ignore();
        return;
    }
#ifndef HAVE_KF6
    // KXmlGui remembers where the panels are; the plain-Qt build does it here.
    if (!m_focus.active)
        QSettings().setValue(QStringLiteral("MainWindow/state"), saveState());
#endif
    MainWindowBase::closeEvent(event);
}

void MainWindow::copy()
{
    if (!m_doc)
        return;
    const QByteArray plain = m_doc->selection("text/plain;charset=utf-8");
    if (plain.isEmpty())
        return;
    auto *mime = new QMimeData;
    mime->setText(QString::fromUtf8(plain));
    const QByteArray html = m_doc->selection("text/html");
    if (!html.isEmpty())
        mime->setHtml(QString::fromUtf8(html));
    QApplication::clipboard()->setMimeData(mime);
}

void MainWindow::cut()
{
    if (!m_doc || m_doc->selection("text/plain;charset=utf-8").isEmpty())
        return;
    copy();
    m_doc->uno(".uno:Delete");
}

void MainWindow::paste()
{
    if (!m_doc)
        return;
    const QMimeData *mime = QApplication::clipboard()->mimeData();
    if (!mime)
        return;
    if (mime->hasHtml() && m_doc->paste("text/html", mime->html().toUtf8()))
        return;
    if (mime->hasText())
        m_doc->paste("text/plain;charset=utf-8", mime->text().toUtf8());
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    const QList<QUrl> urls = event->mimeData()->urls();
    for (const QUrl &url : urls) {
        if (url.isLocalFile())
            openPath(url.toLocalFile());
    }
}

namespace
{
void fillMenu(QMenu *menu, const QJsonArray &items, const std::function<void(const QString &)> &run)
{
    for (const QJsonValue &v : items) {
        const QJsonObject item = v.toObject();
        const QString type = item.value(QStringLiteral("type")).toString();
        const QString text = item.value(QStringLiteral("text")).toString();
        if (type == QLatin1String("separator")) {
            menu->addSeparator();
        } else if (type == QLatin1String("info")) {
            QAction *note = menu->addAction(text);
            note->setEnabled(false);
        } else if (type == QLatin1String("menu")) {
            fillMenu(menu->addMenu(text), item.value(QStringLiteral("menu")).toArray(), run);
        } else {
            const QString command = item.value(QStringLiteral("command")).toString();
            QAction *action = menu->addAction(text);
            action->setData(command);
            if (item.contains(QStringLiteral("checked"))) {
                action->setCheckable(true);
                action->setChecked(item.value(QStringLiteral("checked")).toString() == QLatin1String("true"));
            }
            QObject::connect(action, &QAction::triggered, menu, [run, command] { run(command); });
        }
    }
}
}

void MainWindow::showContextMenu(const QJsonArray &raw)
{
    const QJsonArray items = LokCommands::cleanContextMenu(raw);
    if (!m_doc || items.isEmpty())
        return;
    QMenu popup(this);
    QPointer<LokDocument> doc(m_doc.get());
    fillMenu(&popup, items, [doc](const QString &command) {
        if (doc)
            doc->uno(command.toUtf8());
    });
    if (LokCommands::isSpellingMenu(raw)) {
        // LibreOffice leaves "Add to Dictionary" out of its menus here; it goes after Ignore All.
        auto *add = new QAction(QIcon::fromTheme(QStringLiteral("list-add")), i18n("&Add to Dictionary"), &popup);
        connect(add, &QAction::triggered, this, &MainWindow::addWordToDictionary);
        QAction *before = nullptr;
        const auto actions = popup.actions();
        for (int i = 0; i < actions.size(); ++i) {
            if (actions[i]->data().toString().startsWith(QStringLiteral(".uno:SpellCheckIgnoreAll")))
                before = i + 1 < actions.size() ? actions[i + 1] : nullptr;
        }
        popup.insertAction(before, add);
    }
    if (QAction *comment = m_actions.value(QStringLiteral("review_comment")); comment->isEnabled()) {
        popup.addSeparator();
        popup.addAction(comment);
    }
    popup.exec(m_view->viewport()->mapToGlobal(m_view->lastContextPos()));
}

void MainWindow::addWordToDictionary()
{
    if (!m_doc)
        return;
    QPointer<LokDocument> doc(m_doc.get());
    // Ignore it in this session now; the personal dictionary covers later sessions.
    doc->uno(".uno:SpellCheckIgnoreAll", UnoArgs::build({UnoArgs::string(QStringLiteral("Type"), QStringLiteral("Spelling"))}));
    LokCommands::wordAtCursor(doc, [this, doc](const QString &word) {
        if (!doc)
            return;
        doc->uno(".uno:GoToPrevWord"); // drop the selection wordAtCursor made
        if (!word.isEmpty() && !WritingTools::addToPersonalDictionary(LokEngine::profileDir(), word))
            statusBar()->showMessage(i18n("Could not save \"%1\" to the dictionary.", word), 5000);
        else if (!word.isEmpty())
            statusBar()->showMessage(i18n("Added \"%1\" to the dictionary.", word), 3000);
    });
}

#ifdef HAVE_WEBENGINE
void MainWindow::sendSelectionToClaude()
{
    const QString text = m_doc ? QString::fromUtf8(m_doc->selection("text/plain;charset=utf-8")) : QString();
    if (text.trimmed().isEmpty()) {
        statusBar()->showMessage(i18n("Select some text in the document first, then send it to Claude."), 5000);
        return;
    }
    m_claudeDock->show();
    m_claudeDock->raise();
    m_claude->addToChat(text);
}
#endif

void MainWindow::showThesaurus()
{
    m_infoDock->show();
    m_infoDock->raise();
    m_infoBox->showThesaurus();
}

void MainWindow::updateGrammarStatus()
{
    const auto &server = LanguageToolServer::instance();
    QString text;
    switch (server.status()) {
    case LanguageToolServer::Status::Off:
        text = i18n("Grammar off");
        break;
    case LanguageToolServer::Status::Running:
    case LanguageToolServer::Status::Remote:
        text = i18n("Grammar on");
        break;
    case LanguageToolServer::Status::Starting:
        text = i18n("Grammar starting…");
        break;
    case LanguageToolServer::Status::Unavailable:
    case LanguageToolServer::Status::Failed:
        text = i18n("Grammar unavailable");
        break;
    }
    m_grammarLabel->setText(text);
    m_grammarLabel->setToolTip(server.statusText());
}

void MainWindow::showWritingToolsSettings()
{
    WritingTools::Settings settings = WritingTools::loadSettings();
    QDialog dialog(this);
    dialog.setWindowTitle(i18n("Writing Tools"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *grammar = new QCheckBox(i18n("Check grammar with LanguageTool"), &dialog);
    grammar->setChecked(settings.grammar);
    auto *url = new QLineEdit(settings.languageToolUrl, &dialog);
    url->setPlaceholderText(QStringLiteral("http://localhost:8081"));
    url->setEnabled(settings.grammar);
    connect(grammar, &QCheckBox::toggled, url, &QLineEdit::setEnabled);
    form->addRow(grammar);
    form->addRow(i18n("LanguageTool server:"), url);
    layout->addLayout(form);

    QString dictionaries = i18n("Spelling: American English (SCOWL 2026.02.25, large) with %1 biblical names and terms.",
                                WritingTools::readWordList(WritingTools::biblicalWordList()).size());
    if (WritingTools::bundledDictionary().isEmpty())
        dictionaries = i18n("Spelling: the system's American English dictionary (Penwright's own was not found).");
    auto *info = new QLabel(dictionaries + QStringLiteral("\n\n") + LanguageToolServer::instance().statusText()
                                + QStringLiteral("\n\n")
                                + i18n("When the server is on this computer, Penwright starts LanguageTool itself. "
                                       "Changes to these settings apply the next time Penwright starts."),
                            &dialog);
    info->setWordWrap(true);
    layout->addWidget(info);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.resize(460, dialog.sizeHint().height());
    if (dialog.exec() != QDialog::Accepted)
        return;
    settings.grammar = grammar->isChecked();
    settings.languageToolUrl = url->text().trimmed().isEmpty() ? QStringLiteral("http://localhost:8081") : url->text().trimmed();
    WritingTools::saveSettings(settings);
    LanguageToolServer::instance().ensureRunning(settings.grammar, QUrl(settings.languageToolUrl));
}
