// SPDX-License-Identifier: GPL-3.0-or-later
#include "notes.h"
#include "lokdocument.h"
#include "unoargs.h"

// Every command here waits for the engine (LokDocument::uno's "wait") so that a following
// step, or a check of where the cursor is, sees its effect.
namespace Notes
{
bool canInsert(LokDocument *doc)
{
    return doc && doc->state(QStringLiteral(".uno:InsertFootnote")) != QLatin1String("disabled");
}

void insert(LokDocument *doc, Kind kind, const QString &mark)
{
    if (!doc)
        return;
    // The two commands name their custom-mark argument differently.
    const bool footnote = kind == Kind::Footnote;
    QByteArray args;
    if (!mark.isEmpty())
        args = UnoArgs::build({UnoArgs::string(footnote ? QStringLiteral("NoteAnchorText") : QStringLiteral("FootnoteAnchorText"), mark)});
    doc->uno(footnote ? QByteArrayLiteral(".uno:InsertFootnote") : QByteArrayLiteral(".uno:InsertEndnote"), args, true);
}

bool cursorInNote(LokDocument *doc, Kind *kind)
{
    // LibreOffice reports no "in a note" state, but notes can't be nested, so "Insert Footnote"
    // is disabled there (as in headers and footers), and note text has its own paragraph style.
    if (!doc || canInsert(doc))
        return false;
    const QString style = doc->state(QStringLiteral(".uno:StyleApply"));
    const bool endnote = style == QLatin1String("Endnote") || doc->state(QStringLiteral(".uno:PageStyleName")) == QLatin1String("Endnote");
    if (!endnote && style != QLatin1String("Footnote"))
        return false;
    if (kind)
        *kind = endnote ? Kind::Endnote : Kind::Footnote;
    return true;
}

void backToReference(LokDocument *doc)
{
    if (!cursorInNote(doc))
        return;
    // This lands just before the mark; step over it so typing carries on after it.
    doc->uno(".uno:JumpToFootnoteOrAnchor", {}, true);
    doc->uno(".uno:GoRight", {}, true);
}

void toggleNoteAndReference(LokDocument *doc)
{
    if (!doc)
        return;
    if (cursorInNote(doc))
        backToReference(doc);
    else
        doc->uno(".uno:JumpToFootnoteOrAnchor", {}, true);
}

void goToNext(LokDocument *doc)
{
    if (!doc)
        return;
    if (cursorInNote(doc))
        doc->uno(".uno:JumpToFootnoteOrAnchor", {}, true); // to its own mark, so "next" is the one after
    doc->uno(".uno:JumpToNextFootnote", {}, true);
}

void goToPrevious(LokDocument *doc)
{
    if (!doc)
        return;
    if (cursorInNote(doc))
        doc->uno(".uno:JumpToFootnoteOrAnchor", {}, true);
    doc->uno(".uno:JumpToPrevFootnote", {}, true);
}
}
