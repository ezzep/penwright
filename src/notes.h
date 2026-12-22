// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

class LokDocument;

/// Footnotes and endnotes. A note is a reference mark in the text (a small raised number)
/// plus the note's own text: at the bottom of the page for a footnote, on pages of their
/// own at the end of the document for an endnote. LibreOffice numbers them by itself.
namespace Notes
{
enum class Kind { Footnote, Endnote };

/// True when a note can go at the cursor. Notes can't go inside a note, a header or a footer.
bool canInsert(LokDocument *doc);
/// Puts a note of @p kind at the cursor and moves the cursor into its text, ready for typing.
/// An empty @p mark numbers it automatically; otherwise @p mark (e.g. "*" or "†") is its mark.
void insert(LokDocument *doc, Kind kind, const QString &mark = {});

/// True while the cursor is in the text of a footnote or endnote. @p kind, if given, gets which.
bool cursorInNote(LokDocument *doc, Kind *kind = nullptr);
/// From a note's text, back to just after its reference mark in the text. Does nothing elsewhere.
void backToReference(LokDocument *doc);
/// From the text, into the note whose mark is at the cursor, or else the first footnote on
/// the page. From a note, back to its mark (like backToReference()).
void toggleNoteAndReference(LokDocument *doc);
/// Moves the cursor to the next (previous) reference mark in the text, from a note too.
void goToNext(LokDocument *doc);
void goToPrevious(LokDocument *doc);
}
