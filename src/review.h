// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QColor>
#include <QDateTime>
#include <QHash>
#include <QRect>
#include <QString>
#include <QVector>

class LokDocument;

/// Comments and tracked changes: what the document holds, and the commands that change it.
/// Both are ordinary document content, saved in .odt and .docx and undone with Undo.
namespace Review
{
struct Comment {
    uint id = 0;
    uint thread = 0; // the id of the comment that starts the conversation (its own id if it's this one)
    QString author;
    QString text;
    QDateTime when; // invalid when the file doesn't say
    bool resolved = false;
    QRect anchor;          // where it is attached, in twips
    QVector<QRect> ranges; // the text it is about, in twips (empty for a comment at a single spot)
};

struct Change {
    enum class Kind { Insert, Delete, Format, Other };
    uint id = 0;
    Kind kind = Kind::Other;
    QString author;
    QString text; // the words added or removed; for other kinds, LibreOffice's description
    QDateTime when;
    QVector<QRect> ranges;
};

/// Every comment, replies included, in the order LibreOffice lists them.
QVector<Comment> comments(LokDocument *doc);
QVector<Change> changes(LokDocument *doc);
/// The color LibreOffice marks each author's changes with.
QHash<QString, QColor> authorColors(LokDocument *doc);

/// Comments on the selected text, or at the cursor when nothing is selected.
void addComment(LokDocument *doc, const QString &text);
void reply(LokDocument *doc, uint commentId, const QString &text);
void editComment(LokDocument *doc, uint commentId, const QString &text);
/// Deletes a comment; @p thread takes its replies along.
void deleteComment(LokDocument *doc, uint commentId, bool thread);
void deleteAllComments(LokDocument *doc);
/// Marks a conversation as dealt with, or opens it again.
void toggleResolved(LokDocument *doc, uint threadId);

bool isTracking(LokDocument *doc);
void setTracking(LokDocument *doc, bool on);
/// Shows the marks in the text, or the text as it would be with every change accepted.
void setChangesShown(LokDocument *doc, bool shown);
/// Selects a change and moves the cursor there.
void goToChange(LokDocument *doc, uint changeId);
void acceptChange(LokDocument *doc, uint changeId);
void rejectChange(LokDocument *doc, uint changeId);

/// The name on your comments and changes: the one set in Penwright, or your account's.
QString authorName();
/// An empty name goes back to the account's.
void setAuthorName(const QString &name);
}
