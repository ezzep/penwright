// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <Qt>

class LokDocument;

/// Headers, footers and page numbers. Like the rest of the engine commands these wrap
/// LibreOffice UNO commands; headers and footers belong to the page style in use.
namespace HeaderFooter
{
enum class Area { Header, Footer };

/// How a page number reads.
enum class NumberFormat {
    Number,      ///< "7"
    PageNumber,  ///< "Page 7"
    PageOfTotal, ///< "Page 7 of 12"
    NumberOfTotal, ///< "7 of 12"
    Dashes,      ///< "- 7 -"
};
/// The format as the user sees it, with @p page and @p total filled in.
QString formatSample(NumberFormat format, int page = 1, int total = 3);

/// LibreOffice's name of the title-page style that "different first page" puts on page 1.
QString firstPageStyle();

/// The page style headers and footers are switched on and off for: the one at the cursor,
/// or the style after it when the cursor is on a different first page.
QString targetPageStyle(LokDocument *doc);

/// True when the page style at the cursor has a header (or footer). Read from the
/// state LibreOffice reports: a JSON object listing the page styles that have one.
bool isOn(LokDocument *doc, Area area);
/// Adds or removes the header (footer) of the page style in use. Adding one puts the cursor in it.
/// Removing one deletes its text: LibreOffice asks first, and LokDocument answers Yes for it,
/// so ask the user before calling this with @p on false.
void setOn(LokDocument *doc, Area area, bool on);

/// True while the cursor is in a header or footer (footnotes can't go there, so LibreOffice
/// disables "Insert Footnote" then, and in notes, which this tells apart). @p area, if given, gets which one.
bool cursorInHeaderFooter(LokDocument *doc, Area *area = nullptr);
/// Moves the cursor into the header (footer) of the page it is on, turning it on first if needed.
void edit(LokDocument *doc, Area area);
/// Moves the cursor from a header or footer back to the page's text. Does nothing in the text.
void backToText(LokDocument *doc);

/// Inserts a page number in @p format at the cursor, as fields that update by themselves.
void insertPageNumber(LokDocument *doc, NumberFormat format);
/// Puts page numbers in the header (footer), aligned @p alignment (left, center or right).
/// An empty area gets just the number; one that already has text gets the number on a
/// line of its own above that text. Turns the area on if it is off, and leaves the cursor where it was.
void addPageNumbers(LokDocument *doc, Area area, Qt::Alignment alignment, NumberFormat format);

/// Remembers where the cursor is (a hidden bookmark), and goes back there, for steps that
/// have to move the cursor around. Saved files never contain the bookmark. Not nestable.
void markCursor(LokDocument *doc);
void returnToMark(LokDocument *doc);

/// Page 1 gets its own page style with no header or footer (a title page), or loses it again.
/// Leaves the cursor where it was.
void setDifferentFirstPage(LokDocument *doc, bool on);
/// True when the cursor is on a page that uses the title-page style.
bool onFirstPageStyle(LokDocument *doc);
}
