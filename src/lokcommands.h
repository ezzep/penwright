// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QColor>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>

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
/// Moves the cursor to the paragraph whose whole text is @p text.
/// @p occurrence picks among paragraphs with the same text (0 = first).
void jumpToParagraph(LokDocument *doc, const QString &text, int occurrence = 0);
/// ICU regular expression matching exactly @p text.
QString exactParagraphPattern(const QString &text);

constexpr int TwipsPerMm100Num = 1440; // twips = mm100 * 1440 / 2540
constexpr int TwipsPerMm100Den = 2540;
}
