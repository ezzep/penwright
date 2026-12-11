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

class DocumentView;
class LokDocument;
class QAction;
class QLabel;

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

public Q_SLOTS:
    void newDocument();
    void openDocument();
    bool save();
    bool saveAs();
    void exportPdf();

protected:
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    QAction *addAction(const QString &name, const QString &text, const QString &icon,
                       const QKeySequence &shortcut, std::function<void()> slot);
    QAction *addUnoToggle(const QString &name, const QString &text, const QString &icon,
                          const QKeySequence &shortcut, const QByteArray &command);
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

    std::unique_ptr<LokDocument> m_doc;
    DocumentView *m_view = nullptr;
    QString m_path;
    bool m_modified = false;
    QHash<QString, QAction *> m_actions;
    QHash<QString, QAction *> m_unoToggles; // ".uno:Bold" -> action
    QLabel *m_pageLabel = nullptr;
    QLabel *m_wordsLabel = nullptr;
    QLabel *m_zoomLabel = nullptr;
};
