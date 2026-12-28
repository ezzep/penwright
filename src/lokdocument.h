// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <LibreOfficeKit/LibreOfficeKit.hxx>

#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QPair>
#include <QRect>
#include <QVector>
#include <memory>
#include <optional>

/// One open document in the LibreOffice engine.
///
/// Coordinates are in twips (1/1440 inch), as LibreOfficeKit uses them.
/// Engine callbacks can arrive on LibreOffice's own thread; this class moves
/// them to the GUI thread and turns them into Qt signals.
class LokDocument : public QObject
{
    Q_OBJECT
public:
    /// Opens @p path (any format LibreOffice reads: .odt, .docx, .lwp, .rtf, ...).
    /// An empty path makes a new blank text document.
    static std::unique_ptr<LokDocument> open(const QString &path, QString *error = nullptr);
    ~LokDocument() override;

    QSize documentSize() const { return m_size; }
    int pageCount() const;

    /// Renders the document area @p twips into an image of @p pixelSize.
    QImage render(const QSize &pixelSize, const QRect &twips) const;

    void postKey(int type, int charCode, int keyCode);
    void postMouse(int type, const QPoint &twips, int count, int buttons, int modifiers);
    /// Tells the engine which part of the document is on screen, in twips. Writer only runs
    /// background work such as automatic spell checking on the visible area.
    void setVisibleArea(const QRect &twips);
    /// Switches between a light and a dark page on screen. Saved files are not affected.
    void setDarkPage(bool dark);
    /// The name put on comments and tracked changes made from now on.
    void setAuthor(const QString &name);
    /// Sends a UNO command. LibreOfficeKit normally queues it to run a moment later; with
    /// @p wait it runs before this returns, so the next call (e.g. selection()) sees its effect.
    /// Don't mix the two in one sequence: a waited command can overtake queued ones.
    void uno(const QByteArray &command, const QByteArray &jsonArgs = {}, bool wait = false);

    /// Saves to @p path. @p format is an extension LibreOffice knows ("odt", "docx", "rtf", "txt", "pdf").
    /// With @p takeOwnership the document now lives at @p path (normal "Save As");
    /// without it a copy is written and the document keeps its place ("Export").
    bool saveAs(const QString &path, const QString &format, bool takeOwnership, QString *error = nullptr);

    /// The current selection as @p mimeType, e.g. "text/plain;charset=utf-8" or "text/html".
    QByteArray selection(const QByteArray &mimeType) const;
    bool paste(const QByteArray &mimeType, const QByteArray &data);

    /// Latest value LibreOffice reported for a command, e.g. state(".uno:Bold") == "true".
    QString state(const QString &command) const { return m_states.value(command); }

    /// Where the text cursor was last reported, in twips (null before the first report).
    QRect cursorRect() const { return m_cursor; }

    /// Page rectangles in twips, top to bottom.
    QVector<QRect> pageRects() const;
    /// Values LibreOffice offers for a command, e.g. ".uno:CharFontName" (fonts and sizes)
    /// or ".uno:StyleApply" (style names). Returns the "commandValues" member.
    QJsonValue commandValues(const QByteArray &command) const;
    /// The engine's whole answer, for commands that name their result differently
    /// (".uno:ViewAnnotations" gives "comments", ".uno:AcceptTrackedChanges" gives "redlines").
    QJsonObject commandObject(const QByteArray &command) const;

    /// For test output: this document's view id, the engine's current view, and the view count.
    QString viewDebug() const;

Q_SIGNALS:
    /// Part of the document needs repainting. An empty rect means everything.
    void invalidated(const QRect &twips);
    void cursorMoved(const QRect &twips);
    void cursorVisibilityChanged(bool visible);
    void selectionChanged(const QVector<QRect> &twips);
    void stateChanged(const QString &command, const QString &value);
    void sizeChanged(const QSize &twips);
    void hyperlinkClicked(const QString &url);
    /// The editing context changed, e.g. "Text", "Table", "Graphic".
    void contextChanged(const QString &context);
    /// The engine wants a context menu shown (after a right-click). @p menu is its item tree:
    /// objects with "text", "type" (command, menu, separator), "command", "enabled" and "menu".
    void contextMenuRequested(const QJsonArray &menu);
    /// A search found nothing (the engine wraps around the document by itself first).
    void searchNotFound(const QString &searchString);
    /// A search found @p count matches (1 for "find next", all of them for "find all").
    void searchFound(const QString &searchString, int count, bool all);
    /// A comment or tracked change was added, removed or changed.
    void reviewChanged();

private:
    explicit LokDocument(lok::Document *doc);
    static void callback(int type, const char *payload, void *data);
    void handleCallback(int type, const QByteArray &payload);
    /// Answers a LibreOffice dialog that would otherwise block the engine (see the .cpp).
    void answerDialog(const QByteArray &payload);
    void refreshSize();
    void initialize();

    void markReady();
    /// Makes this document's view the engine's current one. LibreOffice sends commands to the
    /// current view, so with several windows open every call must select its own view first.
    void activate() const;
    /// Makes LibreOffice treat this document's window as the active one again (see uno()).
    void reactivateFrame();

    std::unique_ptr<lok::Document> m_doc;
    int m_spareViewId = -1;
    QSize m_size;
    QRect m_visibleArea;
    // LibreOffice drops UNO commands sent before the new view is up, so hold them until it is.
    bool m_ready = false;
    int m_viewId = -1;
    QString m_author;
    QVector<QPair<QByteArray, QByteArray>> m_pendingUno;
    QHash<QString, QString> m_states;
    QRect m_cursor;
    bool m_bgra = true;
};

/// LibreOffice's lock file for an open document (".~lock.<name>#" next to it).
/// If one exists when we open a file, LibreOffice silently opens it read-only.
struct DocumentLock {
    QString user;
    QString host;
    QString since;
    QString profile;
};
QString lockFilePath(const QString &documentPath);
/// The lock on @p documentPath, if any.
std::optional<DocumentLock> documentLock(const QString &documentPath);
/// Deletes a stale lock (e.g. left by a crash) so the file can be edited.
bool removeDocumentLock(const QString &documentPath);

/// Parses "x, y, w, h" (or JSON with a "rectangle" key). Returns a null rect for "EMPTY" or bad input.
QRect parseLokRect(const QByteArray &payload);
QVector<QRect> parseLokRects(const QByteArray &payload);
