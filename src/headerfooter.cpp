// SPDX-License-Identifier: GPL-3.0-or-later
#include "headerfooter.h"
#include "i18n.h"
#include "lokdocument.h"
#include "notes.h"
#include "unoargs.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

// Every command here waits for the engine (LokDocument::uno's "wait"): the steps depend on
// where the previous one left the cursor, and some read the document in between.
namespace HeaderFooter
{
namespace
{
QByteArray areaCommand(Area area)
{
    return area == Area::Header ? QByteArrayLiteral(".uno:InsertPageHeader") : QByteArrayLiteral(".uno:InsertPageFooter");
}

QByteArray jumpCommand(Area area)
{
    // In the text these go to the page's header (footer); in a header they go back to the
    // top of the page's text, in a footer to the bottom of it.
    return area == Area::Header ? QByteArrayLiteral(".uno:JumpToHeader") : QByteArrayLiteral(".uno:JumpToFooter");
}

void insertText(LokDocument *doc, const QString &text)
{
    if (!text.isEmpty())
        doc->uno(".uno:InsertText", UnoArgs::build({UnoArgs::string(QStringLiteral("Text"), text)}), true);
}

const QString CursorMark = QStringLiteral("__PenwrightCursor");

QByteArray markArgs(const char *name)
{
    return UnoArgs::build({UnoArgs::string(QString::fromLatin1(name), CursorMark)});
}

QByteArray alignCommand(Qt::Alignment alignment)
{
    if (alignment & Qt::AlignLeft)
        return QByteArrayLiteral(".uno:LeftPara");
    if (alignment & Qt::AlignRight)
        return QByteArrayLiteral(".uno:RightPara");
    return QByteArrayLiteral(".uno:CenterPara");
}

/// The text of the paragraph from the cursor on (the cursor stays where it is).
QString paragraphText(LokDocument *doc)
{
    // Only paragraph-wide moves here: in a header, "start/end of document" behave
    // differently between LibreOffice versions (on 26.x they can leave the header).
    doc->uno(".uno:EndOfParaSel", {}, true);
    const QString text = QString::fromUtf8(doc->selection("text/plain;charset=utf-8"));
    doc->uno(".uno:GoToStartOfPara", {}, true);
    return text;
}
}

QString formatSample(NumberFormat format, int page, int total)
{
    switch (format) {
    case NumberFormat::Number:
        return QString::number(page);
    case NumberFormat::PageNumber:
        return i18n("Page %1", page);
    case NumberFormat::PageOfTotal:
        return i18n("Page %1 of %2", QString::number(page), QString::number(total));
    case NumberFormat::NumberOfTotal:
        return i18n("%1 of %2", QString::number(page), QString::number(total));
    case NumberFormat::Dashes:
        return QStringLiteral("- %1 -").arg(page);
    }
    return QString::number(page);
}

QString firstPageStyle()
{
    return QStringLiteral("First Page");
}

QString targetPageStyle(LokDocument *doc)
{
    QString style = doc ? doc->state(QStringLiteral(".uno:PageStyleName")) : QString();
    // The title page's style hands over to the normal one after page 1; headers and footers
    // belong on that one.
    if (style.isEmpty() || style == firstPageStyle())
        style = QStringLiteral("Default Page Style");
    return style;
}

bool isOn(LokDocument *doc, Area area)
{
    if (!doc)
        return false;
    const QJsonObject styles =
        QJsonDocument::fromJson(doc->state(QString::fromLatin1(areaCommand(area))).toUtf8()).object();
    // LibreOffice 24 sends true, 25+ the string "true".
    const QJsonValue on = styles.value(targetPageStyle(doc));
    return on.toBool() || on.toString() == QLatin1String("true");
}

void setOn(LokDocument *doc, Area area, bool on)
{
    if (!doc)
        return;
    if (on) {
        doc->uno(areaCommand(area), UnoArgs::build({UnoArgs::string(QStringLiteral("PageStyle"), targetPageStyle(doc)),
                                                    UnoArgs::boolean(QStringLiteral("On"), true)}),
                 true);
        return;
    }
    // Insert Header/Footer with On=false first asks "delete it and its text?" in a dialog
    // that blocks the engine. The sidebar's switch (the page style at the cursor) doesn't ask.
    markCursor(doc);
    backToText(doc);
    if (onFirstPageStyle(doc) && doc->pageCount() > 1)
        doc->uno(".uno:GoToEndOfDoc", {}, true); // the title page's style has none
    const QString item = area == Area::Header ? QStringLiteral("SwPageHeaderItem") : QStringLiteral("SwPageFooterItem");
    doc->uno(".uno:" + item.toLatin1(), UnoArgs::build({UnoArgs::boolean(item, false)}), true);
    returnToMark(doc);
}

bool cursorInHeaderFooter(LokDocument *doc, Area *area)
{
    // Footnotes are disabled in notes too, and footnote text sits low on the page like a footer.
    if (!doc || Notes::canInsert(doc) || Notes::cursorInNote(doc))
        return false;
    const QRect cursor = doc->cursorRect();
    const QVector<QRect> pages = doc->pageRects();
    for (const QRect &page : pages) {
        if (cursor.y() >= page.top() && cursor.y() <= page.bottom()) {
            if (area)
                *area = cursor.center().y() < page.center().y() ? Area::Header : Area::Footer;
            return true;
        }
    }
    return false;
}

void backToText(LokDocument *doc)
{
    Area area;
    if (cursorInHeaderFooter(doc, &area))
        doc->uno(jumpCommand(area), {}, true);
}

void edit(LokDocument *doc, Area area)
{
    if (!doc)
        return;
    Area current;
    if (cursorInHeaderFooter(doc, &current)) {
        if (current == area)
            return;
        backToText(doc);
    }
    // The title page has no header or footer to go into; use the last page's.
    if (onFirstPageStyle(doc) && doc->pageCount() > 1)
        doc->uno(".uno:GoToEndOfDoc", {}, true);
    if (isOn(doc, area))
        doc->uno(jumpCommand(area), {}, true);
    else
        setOn(doc, area, true); // puts the cursor in the new header (footer)
}

void insertPageNumber(LokDocument *doc, NumberFormat format)
{
    if (!doc)
        return;
    const auto number = [doc] { doc->uno(".uno:InsertPageNumberField", {}, true); };
    const auto total = [doc] { doc->uno(".uno:InsertPageCountField", {}, true); };
    // UNO commands run in order, so the words and the fields land in sequence.
    switch (format) {
    case NumberFormat::Number:
        number();
        break;
    case NumberFormat::PageNumber:
        insertText(doc, i18n("Page") + QLatin1Char(' '));
        number();
        break;
    case NumberFormat::PageOfTotal:
        insertText(doc, i18n("Page") + QLatin1Char(' '));
        number();
        insertText(doc, QLatin1Char(' ') + i18n("of") + QLatin1Char(' '));
        total();
        break;
    case NumberFormat::NumberOfTotal:
        number();
        insertText(doc, QLatin1Char(' ') + i18n("of") + QLatin1Char(' '));
        total();
        break;
    case NumberFormat::Dashes:
        insertText(doc, QStringLiteral("- "));
        number();
        insertText(doc, QStringLiteral(" -"));
        break;
    }
}

void markCursor(LokDocument *doc)
{
    if (!doc)
        return;
    doc->uno(".uno:DeleteBookmark", markArgs("Bookmark"), true); // a leftover one would get a new name
    doc->uno(".uno:InsertBookmark", markArgs("Bookmark"), true);
}

void returnToMark(LokDocument *doc)
{
    if (!doc)
        return;
    doc->uno(".uno:JumpToMark", markArgs("Bookmark"), true);
    doc->uno(".uno:DeleteBookmark", markArgs("Bookmark"), true);
}

void addPageNumbers(LokDocument *doc, Area area, Qt::Alignment alignment, NumberFormat format)
{
    if (!doc)
        return;
    markCursor(doc);
    const bool wasOn = isOn(doc, area);
    edit(doc, area); // the cursor is now at the start of its text
    if (wasOn && !paragraphText(doc).trimmed().isEmpty()) {
        // Give the number a line of its own above the text already there.
        doc->uno(".uno:InsertPara", {}, true);
        doc->uno(".uno:GoUp", {}, true);
    }
    doc->uno(alignCommand(alignment), {}, true);
    insertPageNumber(doc, format);
    returnToMark(doc);
}

void setDifferentFirstPage(LokDocument *doc, bool on)
{
    if (!doc)
        return;
    markCursor(doc);
    backToText(doc);
    doc->uno(".uno:GoToStartOfDoc", {}, true);
    // LibreOffice's "First Page" style has no header or footer and is followed by the
    // normal page style, so only page 1 changes.
    // The normal style is "Default Page Style" to LibreOffice 24 and "Standard" (its
    // internal name) to 26; each ignores the name it doesn't know.
    const QStringList styles = on ? QStringList{firstPageStyle()}
                                  : QStringList{QStringLiteral("Standard"), QStringLiteral("Default Page Style")};
    for (const QString &style : styles)
        doc->uno(".uno:StyleApply", UnoArgs::build({UnoArgs::string(QStringLiteral("Style"), style),
                                                    UnoArgs::string(QStringLiteral("FamilyName"), QStringLiteral("PageStyles"))}),
                 true);
    returnToMark(doc);
}

bool onFirstPageStyle(LokDocument *doc)
{
    return doc && doc->state(QStringLiteral(".uno:PageStyleName")) == firstPageStyle();
}
}
