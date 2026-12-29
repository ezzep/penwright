// SPDX-License-Identifier: GPL-3.0-or-later
#include "review.h"
#include "lokdocument.h"
#include "unoargs.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QTextDocumentFragment>

#ifndef Q_OS_WIN
#include <pwd.h>
#include <unistd.h>
#endif

namespace Review
{
namespace
{
const QString AuthorKey = QStringLiteral("Review/authorName");

QDateTime parseTime(const QString &iso)
{
    // "2026-12-24T05:44:01,957437571": the fraction is optional and longer than Qt reads.
    const QDateTime when = QDateTime::fromString(iso.left(19), Qt::ISODate);
    return when.isValid() && when.date().year() > 1970 ? when : QDateTime();
}

uint idOf(const QJsonValue &value)
{
    return value.toVariant().toUInt(); // a number or a string, depending on the version
}

QByteArray idArg(uint id)
{
    return UnoArgs::build({UnoArgs::string(QStringLiteral("Id"), QString::number(id))});
}

/// While changes are tracked, LibreOffice would record adding or deleting a comment as a
/// change of its own ("Deleted: Note") to accept or reject. Comments aren't part of the
/// text, so switch tracking off around @p run.
template<typename Run>
void untracked(LokDocument *doc, Run run)
{
    const bool tracking = isTracking(doc);
    if (tracking)
        setTracking(doc, false);
    run();
    if (tracking)
        setTracking(doc, true);
}
}

QVector<Comment> comments(LokDocument *doc)
{
    QVector<Comment> result;
    if (!doc)
        return result;
    QHash<uint, uint> parents;
    const QJsonArray list = doc->commandObject(".uno:ViewAnnotations").value(QStringLiteral("comments")).toArray();
    for (const QJsonValue &v : list) {
        const QJsonObject o = v.toObject();
        Comment c;
        c.id = idOf(o.value(QStringLiteral("id")));
        parents.insert(c.id, idOf(o.value(QStringLiteral("parentId"))));
        c.author = o.value(QStringLiteral("author")).toString();
        // LibreOffice 24 gives plain text, newer versions HTML.
        c.text = o.contains(QStringLiteral("text"))
            ? o.value(QStringLiteral("text")).toString()
            : QTextDocumentFragment::fromHtml(o.value(QStringLiteral("html")).toString()).toPlainText();
        c.resolved = o.value(QStringLiteral("resolved")).toVariant().toBool();
        c.when = parseTime(o.value(QStringLiteral("dateTime")).toString());
        c.anchor = parseLokRect(o.value(QStringLiteral("anchorPos")).toString().toUtf8());
        c.ranges = parseLokRects(o.value(QStringLiteral("textRange")).toString().toUtf8());
        result.append(c);
    }
    for (Comment &c : result) {
        c.thread = c.id;
        // Bounded, in case a damaged file has a comment replying to itself.
        for (int i = 0; i < result.size() && parents.contains(parents.value(c.thread)); ++i)
            c.thread = parents.value(c.thread);
    }
    return result;
}

QVector<Change> changes(LokDocument *doc)
{
    QVector<Change> result;
    if (!doc)
        return result;
    const QJsonArray list = doc->commandObject(".uno:AcceptTrackedChanges").value(QStringLiteral("redlines")).toArray();
    for (const QJsonValue &v : list) {
        const QJsonObject o = v.toObject();
        Change c;
        c.id = idOf(o.value(QStringLiteral("index")));
        c.author = o.value(QStringLiteral("author")).toString();
        const QString type = o.value(QStringLiteral("type")).toString();
        c.kind = type == QLatin1String("Insert") ? Change::Kind::Insert
            : type == QLatin1String("Delete")    ? Change::Kind::Delete
            : type == QLatin1String("Format") || type == QLatin1String("ParagraphFormat") ? Change::Kind::Format
                                                                                          : Change::Kind::Other;
        c.text = o.value(QStringLiteral("description")).toString();
        if (c.kind == Change::Kind::Insert || c.kind == Change::Kind::Delete) {
            // The description reads: Insert “the words”
            static const QRegularExpression quoted(QStringLiteral("[“\"'](.*)[”\"']"), QRegularExpression::DotMatchesEverythingOption);
            const auto m = quoted.match(c.text);
            if (m.hasMatch())
                c.text = m.captured(1);
        }
        // LibreOffice itself tracks comments coming and going, as the text "Note", and says so here.
        const QString remark = o.value(QStringLiteral("comment")).toString();
        if (remark == QLatin1String("Comment added") || remark == QLatin1String("Comment deleted")) {
            c.kind = Change::Kind::Other;
            c.text = remark;
        }
        c.when = parseTime(o.value(QStringLiteral("dateTime")).toString());
        c.ranges = parseLokRects(o.value(QStringLiteral("textRange")).toString().toUtf8());
        result.append(c);
    }
    return result;
}

QHash<QString, QColor> authorColors(LokDocument *doc)
{
    QHash<QString, QColor> result;
    if (!doc)
        return result;
    const QJsonArray list = doc->commandObject(".uno:TrackedChangeAuthors").value(QStringLiteral("authors")).toArray();
    for (const QJsonValue &v : list) {
        const QJsonObject o = v.toObject();
        result.insert(o.value(QStringLiteral("name")).toString(),
                      QColor::fromRgb(QRgb(o.value(QStringLiteral("color")).toVariant().toUInt() & 0xffffff)));
    }
    return result;
}

void addComment(LokDocument *doc, const QString &text)
{
    if (!doc)
        return;
    untracked(doc, [&] {
        doc->uno(".uno:InsertAnnotation", UnoArgs::build({UnoArgs::string(QStringLiteral("Text"), text)}), true);
    });
}

void reply(LokDocument *doc, uint commentId, const QString &text)
{
    if (!doc)
        return;
    untracked(doc, [&] {
        doc->uno(".uno:ReplyComment", UnoArgs::build({UnoArgs::string(QStringLiteral("Id"), QString::number(commentId)),
                                                      UnoArgs::string(QStringLiteral("Text"), text)}), true);
    });
}

void editComment(LokDocument *doc, uint commentId, const QString &text)
{
    if (doc)
        doc->uno(".uno:EditAnnotation", UnoArgs::build({UnoArgs::string(QStringLiteral("Id"), QString::number(commentId)),
                                                        UnoArgs::string(QStringLiteral("Text"), text)}), true);
}

void deleteComment(LokDocument *doc, uint commentId, bool thread)
{
    if (!doc)
        return;
    // One by one, replies first: LibreOffice's DeleteCommentThread only starts the job and
    // finishes later, when tracking would be on again.
    QVector<uint> ids;
    if (thread) {
        for (const Comment &c : comments(doc))
            if (c.thread == commentId && c.id != commentId)
                ids.prepend(c.id);
    }
    ids.append(commentId);
    untracked(doc, [&] {
        for (uint id : std::as_const(ids))
            doc->uno(".uno:DeleteComment", idArg(id), true);
    });
}

void deleteAllComments(LokDocument *doc)
{
    if (!doc)
        return;
    untracked(doc, [&] { doc->uno(".uno:DeleteAllNotes", {}, true); });
}

void toggleResolved(LokDocument *doc, uint threadId)
{
    if (doc)
        doc->uno(".uno:ResolveCommentThread", idArg(threadId), true);
}

bool isTracking(LokDocument *doc)
{
    return doc && doc->state(QStringLiteral(".uno:TrackChanges")) == QLatin1String("true");
}

void setTracking(LokDocument *doc, bool on)
{
    if (doc)
        doc->uno(".uno:TrackChanges", UnoArgs::build({UnoArgs::boolean(QStringLiteral("TrackChanges"), on)}), true);
}

void setChangesShown(LokDocument *doc, bool shown)
{
    if (doc)
        doc->uno(".uno:ShowTrackedChanges", UnoArgs::build({UnoArgs::boolean(QStringLiteral("ShowTrackedChanges"), shown)}), true);
}

void goToChange(LokDocument *doc, uint changeId)
{
    if (doc)
        doc->uno(".uno:NextTrackedChange", UnoArgs::build({UnoArgs::longValue(QStringLiteral("NextTrackedChange"), changeId)}), true);
}

void acceptChange(LokDocument *doc, uint changeId)
{
    if (doc)
        doc->uno(".uno:AcceptTrackedChange", UnoArgs::build({UnoArgs::longValue(QStringLiteral("AcceptTrackedChange"), changeId)}), true);
}

void rejectChange(LokDocument *doc, uint changeId)
{
    if (doc)
        doc->uno(".uno:RejectTrackedChange", UnoArgs::build({UnoArgs::longValue(QStringLiteral("RejectTrackedChange"), changeId)}), true);
}

QString authorName()
{
    const QString chosen = QSettings().value(AuthorKey).toString().trimmed();
    if (!chosen.isEmpty())
        return chosen;
#ifdef Q_OS_WIN
    const QString account = qEnvironmentVariable("USERNAME");
#else
    QString account;
    if (const passwd *user = getpwuid(getuid())) {
        // The account's full name comes first in this field, before any commas.
        account = QString::fromLocal8Bit(user->pw_gecos).section(QLatin1Char(','), 0, 0).trimmed();
        if (account.isEmpty())
            account = QString::fromLocal8Bit(user->pw_name);
    }
#endif
    return account.isEmpty() ? QStringLiteral("Author") : account;
}

void setAuthorName(const QString &name)
{
    if (name.trimmed().isEmpty())
        QSettings().remove(AuthorKey);
    else
        QSettings().setValue(AuthorKey, name.trimmed());
}
}
