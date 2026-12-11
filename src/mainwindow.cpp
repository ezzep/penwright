// SPDX-License-Identifier: GPL-3.0-or-later
#include "mainwindow.h"
#include "actionlayout.h"
#include "documentview.h"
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
#include <QMimeData>
#include <QStatusBar>
#include <QStandardPaths>
#include <QToolButton>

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
    setCentralWidget(m_view);

    setupActions();
    setupStatusBar();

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
#endif
}

MainWindow::~MainWindow()
{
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
    action->setShortcut(shortcut);
    QWidget::addAction(action);
#endif
    m_actions.insert(name, action);
    return action;
}

QAction *MainWindow::addUnoToggle(const QString &name, const QString &text, const QString &icon,
                                  const QKeySequence &shortcut, const QByteArray &command)
{
    QAction *action = addAction(name, text, icon, shortcut, [this, command] {
        if (m_doc)
            m_doc->uno(command);
    });
    action->setCheckable(true);
    // The engine reports the real state back; don't let Qt flip the check mark on its own.
    connect(action, &QAction::triggered, action, [this, action, command] {
        if (m_doc)
            action->setChecked(m_doc->state(QString::fromLatin1(command)) == QLatin1String("true"));
    });
    m_unoToggles.insert(QString::fromLatin1(command), action);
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

    addAction(QStringLiteral("view_zoom_in"), i18n("Zoom &In"), QStringLiteral("zoom-in"),
              QKeySequence::ZoomIn, [this] { m_view->zoomIn(); });
    addAction(QStringLiteral("view_zoom_out"), i18n("Zoom &Out"), QStringLiteral("zoom-out"),
              QKeySequence::ZoomOut, [this] { m_view->zoomOut(); });
    addAction(QStringLiteral("view_actual_size"), i18n("Zoom to &100%"), QStringLiteral("zoom-original"),
              QKeySequence(Qt::CTRL | Qt::Key_0), [this] { m_view->setZoom(1.0); });
    addAction(QStringLiteral("view_zoom_page_width"), i18n("Zoom to Page &Width"), QStringLiteral("zoom-fit-width"),
              QKeySequence(), [this] { m_view->zoomToPageWidth(); });

    addUnoToggle(QStringLiteral("format_bold"), i18n("&Bold"), QStringLiteral("format-text-bold"),
                 QKeySequence::Bold, ".uno:Bold");
    addUnoToggle(QStringLiteral("format_italic"), i18n("&Italic"), QStringLiteral("format-text-italic"),
                 QKeySequence::Italic, ".uno:Italic");
    addUnoToggle(QStringLiteral("format_underline"), i18n("&Underline"), QStringLiteral("format-text-underline"),
                 QKeySequence::Underline, ".uno:Underline");
    addUnoToggle(QStringLiteral("format_align_left"), i18n("Align &Left"), QStringLiteral("format-justify-left"),
                 QKeySequence(Qt::CTRL | Qt::Key_L), ".uno:LeftPara");
    addUnoToggle(QStringLiteral("format_align_center"), i18n("&Center"), QStringLiteral("format-justify-center"),
                 QKeySequence(Qt::CTRL | Qt::Key_E), ".uno:CenterPara");
    addUnoToggle(QStringLiteral("format_align_right"), i18n("Align &Right"), QStringLiteral("format-justify-right"),
                 QKeySequence(Qt::CTRL | Qt::Key_R), ".uno:RightPara");
    addUnoToggle(QStringLiteral("format_align_justify"), i18n("&Justify"), QStringLiteral("format-justify-fill"),
                 QKeySequence(Qt::CTRL | Qt::Key_J), ".uno:JustifyPara");
}

void MainWindow::setupStatusBar()
{
    m_pageLabel = new QLabel(this);
    m_wordsLabel = new QLabel(this);
    m_zoomLabel = new QLabel(this);
    statusBar()->addWidget(m_pageLabel);
    statusBar()->addWidget(m_wordsLabel, 1);

    auto *zoomOut = new QToolButton(this);
    zoomOut->setDefaultAction(m_actions.value(QStringLiteral("view_zoom_out")));
    zoomOut->setAutoRaise(true);
    auto *zoomIn = new QToolButton(this);
    zoomIn->setDefaultAction(m_actions.value(QStringLiteral("view_zoom_in")));
    zoomIn->setAutoRaise(true);
    statusBar()->addPermanentWidget(zoomOut);
    statusBar()->addPermanentWidget(m_zoomLabel);
    statusBar()->addPermanentWidget(zoomIn);

    const auto showZoom = [this](double zoom) { m_zoomLabel->setText(i18n("%1%", qRound(zoom * 100))); };
    connect(m_view, &DocumentView::zoomChanged, this, showZoom);
    showZoom(m_view->zoom());
}

bool MainWindow::load(const QString &path)
{
    QString error;
    auto doc = LokDocument::open(path, &error);
    if (!doc) {
        QMessageBox::warning(this, i18n("Could Not Open"),
                             i18n("Could not open %1.\n\n%2", QFileInfo(path).fileName(), error));
        return false;
    }

    m_view->setDocument(nullptr);
    m_doc = std::move(doc);
    m_view->setDocument(m_doc.get());
    connect(m_doc.get(), &LokDocument::stateChanged, this, &MainWindow::onStateChanged);
    connect(m_doc.get(), &LokDocument::hyperlinkClicked, this, [](const QString &url) {
        QDesktopServices::openUrl(QUrl(url));
    });

    // Old or foreign formats (.lwp, .doc, ...) open fine but are saved as new files.
    m_path = saveFormatFor(path).isEmpty() ? QString() : QFileInfo(path).absoluteFilePath();
    m_modified = false;
    m_pageLabel->clear();
    m_wordsLabel->clear();
    setProperty("sourcePath", path.isEmpty() ? QString() : QFileInfo(path).absoluteFilePath());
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
        m_pageLabel->setText(value);
    } else if (command == QLatin1String(".uno:StateWordCount")) {
        m_wordsLabel->setText(value);
    } else if (QAction *toggle = m_unoToggles.value(command)) {
        toggle->setChecked(value == QLatin1String("true"));
    }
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

bool MainWindow::maybeSave()
{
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
