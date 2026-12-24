// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "review.h"

#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QWidget>

class DocumentView;
class LokDocument;
class QFrame;
class QPlainTextEdit;
class QPushButton;

/// The strip beside the page with a card for every comment and tracked change, level with
/// the text it belongs to. It is there only while the document has some (or one is being
/// written). Cards scroll with the page; where they crowd, they stack downwards.
class ReviewMargin : public QWidget
{
    Q_OBJECT
public:
    explicit ReviewMargin(DocumentView *view);

    void setDocument(LokDocument *doc);
    /// View > Show Comments & Changes. Off hides the strip even when there is something to show.
    void setShown(bool shown);
    bool isShown() const { return m_shown; }

    /// Opens an empty card for a comment on the selection (or the cursor's spot).
    void startComment();
    /// Saves the comment, reply or edit being typed, if any. Returns true if the document changed.
    bool commitDraft();
    void cancelDraft();
    bool isWriting() const { return m_draft.mode != Draft::None; }

    /// Brings the next (or previous) conversation into view, going around at the end.
    void stepComment(bool forward);
    /// The same for tracked changes; it also selects the change, ready to accept or reject.
    void stepChange(bool forward);

    /// The open card: "c<conversation>", "r<change>", or empty.
    QString activeKey() const { return m_active; }
    int commentCount() const; // conversations, not counting replies
    int changeCount() const { return m_changes.size(); }

    /// Reads the comments and changes again now (it happens by itself after every edit).
    void refresh();

Q_SIGNALS:
    void countsChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Draft {
        enum Mode { None, New, Reply, Edit } mode = None;
        uint thread = 0;
        uint comment = 0; // the one being edited
        QRect anchor;     // for a new comment
    };
    struct Item {
        QString key; // "c<thread>", "r<change>" or "new"
        QRect anchor;
        QVector<QRect> ranges;
        QColor color;
        QVector<Review::Comment> thread;
        int change = -1; // index in m_changes
    };

    void scheduleRefresh(int ms);
    void updateItems();
    void updateVisibility();
    void makeRoom();
    void layoutCards();
    void updateMarks();
    void setActive(const QString &key, bool fromCursor);
    void followCursor();
    void activateItem(const Item &item);
    const Item *findItem(const QString &key) const;
    QString signature(const Item &item) const;
    QFrame *buildCard(const Item &item);
    void addCommentTo(QFrame *card, const Review::Comment &comment, bool active);
    void beginWriting(Draft::Mode mode, uint thread, uint comment, const QString &text);
    void dropCard(const QString &key);
    QColor colorFor(const QString &author) const;

    DocumentView *m_view;
    QPointer<LokDocument> m_doc;
    bool m_shown = true;
    QVector<Review::Comment> m_comments;
    QVector<Review::Change> m_changes;
    QHash<QString, QColor> m_colors;
    QVector<Item> m_items; // in document order
    QHash<QString, QFrame *> m_cards; // only those near the visible part of the page
    QHash<QString, QString> m_signatures;
    QString m_active;
    bool m_activeFromCursor = true;
    QTimer m_refresh;

    Draft m_draft;
    QWidget *m_editor = nullptr; // moved into whichever card is being written in
    QPlainTextEdit *m_text = nullptr;
    QPushButton *m_save = nullptr;
    bool m_building = false;

    double m_zoomBefore = 0; // the zoom to go back to when the strip closes
    double m_zoomFitted = 0;
    int m_viewWidth = 0;
};
