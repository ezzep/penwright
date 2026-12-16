// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QColor>
#include <QJsonArray>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

class LokDocument;

/// Formatting and navigation commands shared by the InfoBox, status bar and menus.
/// Each one is a thin wrapper over a LibreOffice UNO command.
namespace LokCommands
{
// Text
void setFont(LokDocument *doc, const QString &family);
void setFontSize(LokDocument *doc, double points);
/// An invalid color means "automatic" (the style's color).
void setTextColor(LokDocument *doc, const QColor &color);
/// An invalid color removes the highlight.
void setHighlight(LokDocument *doc, const QColor &color);
QStringList fontNames(LokDocument *doc);
/// LibreOffice reports colors as 0xRRGGBB, or -1 for automatic.
QColor colorFromState(const QString &value);

// Paragraph
void setParagraphStyle(LokDocument *doc, const QString &style);
QStringList paragraphStyles(LokDocument *doc);

// Page sizes are in hundredths of a millimeter, LibreOffice's page unit.
struct PaperSize {
    QString name;
    QSize mm100;
};
QVector<PaperSize> paperSizes();
void setPageSize(LokDocument *doc, const QSize &mm100);
void setMargins(LokDocument *doc, int mm100);

// Navigation
struct Heading {
    int level = 1;
    QString text;
};
/// The document's headings, in order. Reads them from an HTML export of the
/// document, which LibreOffice writes with <h1>..<h6> for outline levels.
QVector<Heading> headings(LokDocument *doc);
/// The document's text, from a plain-text export (empty on failure).
QString plainText(LokDocument *doc);
/// Moves the cursor to the paragraph whose whole text is @p text.
/// @p occurrence picks among paragraphs with the same text (0 = first).
void jumpToParagraph(LokDocument *doc, const QString &text, int occurrence = 0);
/// ICU regular expression matching exactly @p text.
QString exactParagraphPattern(const QString &text);

// Find & Replace
struct SearchOptions {
    QString text;
    QString replacement;
    bool matchCase = false;
    bool wholeWords = false;
    bool regularExpression = false;
    bool backward = false;
};
enum class SearchCommand { Find = 0, FindAll = 1, Replace = 2, ReplaceAll = 3 };
/// The arguments of .uno:ExecuteSearch for @p options.
QByteArray searchArgs(const SearchOptions &options, SearchCommand command);
/// Runs a search. The engine wraps around the end of the document by itself and answers
/// with LokDocument::searchFound or LokDocument::searchNotFound. "Replace" replaces the
/// current match (if the selection is one) and then finds the next.
void search(LokDocument *doc, const SearchOptions &options, SearchCommand command);

// Context menus and writing tools
/// The engine's context menu with what Penwright can't do taken out: disabled items,
/// items that open LibreOffice dialogs (there are none in Penwright), and the separators
/// and submenus left empty by that. Mnemonic tildes are removed from the text. The grammar
/// checker's explanation comes back as an item of type "info" with no command.
QJsonArray cleanContextMenu(const QJsonArray &menu);
/// True for the menu LibreOffice shows on a misspelled word.
bool isSpellingMenu(const QJsonArray &menu);
/// Selects the word at the cursor and reports it to @p done (empty if there is none).
/// The engine runs commands asynchronously, so the answer arrives later.
void wordAtCursor(LokDocument *doc, const std::function<void(const QString &)> &done);
/// Replaces the word at the cursor with @p replacement.
void replaceWordAtCursor(LokDocument *doc, const QString &replacement);

constexpr int TwipsPerMm100Num = 1440; // twips = mm100 * 1440 / 2540
constexpr int TwipsPerMm100Den = 2540;
}
