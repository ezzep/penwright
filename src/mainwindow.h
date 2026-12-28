// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef HAVE_KF6
#include <KXmlGuiWindow>
using MainWindowBase = KXmlGuiWindow;
#else
#include <QMainWindow>
using MainWindowBase = QMainWindow;
#endif

#include <QHash>
#include <QKeySequence>
#include <functional>
#include <memory>

class DocumentOutline;
class DocumentPrinter;
class DocumentView;
class FindReplaceBar;
#include "headerfooter.h"
#include "notes.h"
#include <QElapsedTimer>
class InfoBox;
class LogosPanel;
class ClaudePanel;
class LokDocument;
class PickerButton;
class QAction;
class QPrinter;
class QJsonArray;
class QDockWidget;
class QLabel;
class QSlider;
class QToolBar;
class RibbonBar;
class ReviewMargin;

class MainWindow : public MainWindowBase
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    /// Opens @p path in this window (empty path: new document). Returns false on failure.
    bool load(const QString &path);
    /// True for an untouched new document, which "Open" may replace.
    bool isPristine() const;

    /// Opens @p path in an untouched window if there is one, otherwise in a new window.
    static void openInWindow(const QString &path);
    /// Shows the batch converter (one for the whole app), with @p paths added to its list.
    static void showConvertDialog(const QStringList &paths = {});

public Q_SLOTS:
    void newDocument();
    void openDocument();
    bool save();
    bool saveAs();
    void exportPdf();
    void print();
    void printPreview();
    /// Opens the Find & Replace bar; with @p replace the replacement field gets the focus.
    void showFindReplace(bool replace = false);

protected:
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    QAction *addAction(const QString &name, const QString &text, const QString &icon,
                       const QKeySequence &shortcut, std::function<void()> slot);
    /// An action that sends a UNO command; its enabled and checked state follow what LibreOffice reports.
    QAction *addUnoAction(const QString &name, const QString &text, const QString &icon,
                          const QKeySequence &shortcut, const QByteArray &command, bool checkable,
                          const QByteArray &args = {});
    void setupActions();
    void setupStatusBar();
    void openPath(const QString &path);
    void updateTitle();
    void onStateChanged(const QString &command, const QString &value);
    bool maybeSave();
    bool writeTo(const QString &path, const QString &format, bool takeOwnership);
    void copy();
    void cut();
    void paste();
    void insertImage();
    void insertTable();
    /// Page > Header / Footer: turns it on (cursor goes into it) or off (after asking).
    void setHeaderFooter(HeaderFooter::Area area, bool on);
    void setDifferentFirstPage(bool on);
    void showPageNumbers();
    /// Updates the Page and note actions to where the cursor is (header, footer, note, text).
    void updateHeaderFooterActions();
    /// Insert > Footnote / Endnote, with an automatic number or @p mark.
    void insertNote(Notes::Kind kind, const QString &mark = {});
    void showNoteDialog();
    void setTableContext(bool inTable);
    void setupReviewActions();
    /// Enables the review actions that have something to act on.
    void updateReviewActions();
    /// Accepts or rejects the change at the cursor (or in the selection) and goes to the next one.
    void decideChange(bool accept);
    void decideAllChanges(bool accept);
    void chooseAuthorName();
    void setFocusMode(bool on);
    void goToPage(int page);
    void showContextMenu(const QJsonArray &menu);
    void addWordToDictionary();
    void showThesaurus();
    /// Puts the selected text into the Claude panel's chat box (opening the panel if needed).
    void sendSelectionToClaude();
    void showWritingToolsSettings();
    void updateGrammarStatus();
    void applyTheme();
    void setupRibbon();
    void setToolbarStyle(bool ribbon);
    void compactSmartIcons();
    /// The page the cursor is on (1-based), from the status bar's page state.
    int currentPage() const;
    /// Prints @p pages on @p printer (CUPS first, then drawing through Qt) and says so in the status bar.
    bool sendToPrinter(const DocumentPrinter &pages, QPrinter *printer, int page, QString *error);

    std::unique_ptr<LokDocument> m_doc;
    DocumentView *m_view = nullptr;
    ReviewMargin *m_review = nullptr;
    FindReplaceBar *m_findBar = nullptr;
    QString m_path;
    bool m_modified = false;
    QHash<QString, QAction *> m_actions;
    QHash<QString, QAction *> m_unoActions; // ".uno:Bold" -> action
    QList<QAction *> m_tableActions;
    DocumentOutline *m_outline = nullptr;
    InfoBox *m_infoBox = nullptr;
    QDockWidget *m_infoDock = nullptr;
    QDockWidget *m_outlineDock = nullptr;
    LogosPanel *m_logos = nullptr;
    QDockWidget *m_logosDock = nullptr;
    ClaudePanel *m_claude = nullptr; // null in builds without Qt WebEngine
    QDockWidget *m_claudeDock = nullptr;
    PickerButton *m_stylePicker = nullptr;
    PickerButton *m_fontPicker = nullptr;
    PickerButton *m_sizePicker = nullptr;
    PickerButton *m_pagePicker = nullptr;
    QLabel *m_wordsLabel = nullptr;
    QLabel *m_grammarLabel = nullptr;
    QLabel *m_trackingLabel = nullptr;
    QLabel *m_zoomLabel = nullptr;
    QSlider *m_zoomSlider = nullptr;
    bool m_inTable = false;
    RibbonBar *m_ribbon = nullptr;
    QToolBar *m_ribbonBar = nullptr; // holds the ribbon so it spans the window above the docks
    /// Page 1 is a title page (its own page style, no header or footer). Learned whenever
    /// the cursor is on page 1, since LibreOffice only reports the style at the cursor.
    bool m_firstPageDifferent = false;
    QElapsedTimer m_firstPageChanged;
    struct FocusRestore {
        bool active = false;
        bool menuBar = true, statusBar = true, tabs = true, maximized = false;
        QHash<QWidget *, bool> visible;
    } m_focus;
};
