// SPDX-License-Identifier: GPL-3.0-or-later
#include "lokcommands.h"
#include "lokdocument.h"
#include "unoargs.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTextDocumentFragment>
#include <QTimer>
#include <memory>

namespace LokCommands
{
void setFont(LokDocument *doc, const QString &family)
{
    if (doc && !family.isEmpty())
        doc->uno(".uno:CharFontName", UnoArgs::build({UnoArgs::string(QStringLiteral("CharFontName.FamilyName"), family)}));
}

void setFontSize(LokDocument *doc, double points)
{
    if (doc && points > 0)
        doc->uno(".uno:FontHeight", UnoArgs::build({UnoArgs::floatValue(QStringLiteral("FontHeight.Height"), points)}));
}

static qint64 colorValue(const QColor &color)
{
    return color.isValid() ? qint64(color.rgb() & 0xFFFFFF) : -1;
}

void setTextColor(LokDocument *doc, const QColor &color)
{
    if (doc)
        doc->uno(".uno:Color", UnoArgs::build({UnoArgs::longValue(QStringLiteral("Color"), colorValue(color))}));
}

void setHighlight(LokDocument *doc, const QColor &color)
{
    if (doc)
        doc->uno(".uno:CharBackColor", UnoArgs::build({UnoArgs::longValue(QStringLiteral("CharBackColor"), colorValue(color))}));
}

QColor colorFromState(const QString &value)
{
    bool ok = false;
    const qint64 v = value.toLongLong(&ok);
    if (!ok || v < 0)
        return {};
    return QColor::fromRgb(QRgb(v & 0xFFFFFF));
}

QStringList fontNames(LokDocument *doc)
{
    if (!doc)
        return {};
    QStringList names = doc->commandValues(".uno:CharFontName").toObject().keys();
    names.sort(Qt::CaseInsensitive);
    return names;
}

void setParagraphStyle(LokDocument *doc, const QString &style)
{
    if (doc && !style.isEmpty())
        doc->uno(".uno:StyleApply", UnoArgs::build({UnoArgs::string(QStringLiteral("Style"), style),
                                                    UnoArgs::string(QStringLiteral("FamilyName"), QStringLiteral("ParagraphStyles"))}));
}

QStringList paragraphStyles(LokDocument *doc)
{
    if (!doc)
        return {};
    QStringList styles;
    const QJsonArray list = doc->commandValues(".uno:StyleApply").toObject().value(QStringLiteral("ParagraphStyles")).toArray();
    for (const QJsonValue &v : list)
        styles << v.toString();
    // The ones people reach for most go first, the rest alphabetically.
    static const QStringList common = {
        QStringLiteral("Default Paragraph Style"), QStringLiteral("Body Text"), QStringLiteral("Title"),
        QStringLiteral("Subtitle"), QStringLiteral("Heading 1"), QStringLiteral("Heading 2"),
        QStringLiteral("Heading 3"), QStringLiteral("Quotations"), QStringLiteral("List Bullet"),
    };
    QStringList first, rest;
    for (const QString &c : common)
        if (styles.contains(c))
            first << c;
    for (const QString &s : std::as_const(styles))
        if (!first.contains(s))
            rest << s;
    rest.sort(Qt::CaseInsensitive);
    return first + rest;
}

QVector<PaperSize> paperSizes()
{
    return {
        {QStringLiteral("Letter (8.5 × 11 in)"), QSize(21590, 27940)},
        {QStringLiteral("Legal (8.5 × 14 in)"), QSize(21590, 35560)},
        {QStringLiteral("A4 (210 × 297 mm)"), QSize(21000, 29700)},
        {QStringLiteral("A5 (148 × 210 mm)"), QSize(14800, 21000)},
        {QStringLiteral("Half Letter (5.5 × 8.5 in)"), QSize(13970, 21590)},
    };
}

void setPageSize(LokDocument *doc, const QSize &mm100)
{
    if (doc && !mm100.isEmpty())
        doc->uno(".uno:AttributePageSize", UnoArgs::build({UnoArgs::longValue(QStringLiteral("AttributePageSize.Width"), mm100.width()),
                                                           UnoArgs::longValue(QStringLiteral("AttributePageSize.Height"), mm100.height())}));
}

void setMargins(LokDocument *doc, int mm100)
{
    if (!doc || mm100 < 0)
        return;
    // LibreOffice 24.x reads the members under the slot's own name; newer versions declare
    // a "Page" parameter and read them under that. Send both; each ignores the other's.
    doc->uno(".uno:PageLRMargin", UnoArgs::build({UnoArgs::longValue(QStringLiteral("PageLRMargin.Left"), mm100),
                                                  UnoArgs::longValue(QStringLiteral("PageLRMargin.Right"), mm100),
                                                  UnoArgs::longValue(QStringLiteral("Page.Left"), mm100),
                                                  UnoArgs::longValue(QStringLiteral("Page.Right"), mm100)}));
    doc->uno(".uno:PageULMargin", UnoArgs::build({UnoArgs::longValue(QStringLiteral("PageULMargin.Upper"), mm100),
                                                  UnoArgs::longValue(QStringLiteral("PageULMargin.Lower"), mm100),
                                                  UnoArgs::longValue(QStringLiteral("Page.Upper"), mm100),
                                                  UnoArgs::longValue(QStringLiteral("Page.Lower"), mm100)}));
}

QVector<Heading> headings(LokDocument *doc)
{
    QVector<Heading> result;
    if (!doc)
        return result;
    QTemporaryDir dir;
    if (!dir.isValid())
        return result;
    const QString path = dir.filePath(QStringLiteral("outline.html"));
    if (!doc->saveAs(path, QStringLiteral("html"), false))
        return result;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return result;
    const QString html = QString::fromUtf8(file.readAll());

    static const QRegularExpression headingRe(QStringLiteral("<h([1-6])\\b[^>]*>(.*?)</h\\1>"),
                                              QRegularExpression::CaseInsensitiveOption
                                                  | QRegularExpression::DotMatchesEverythingOption);
    auto it = headingRe.globalMatch(html);
    while (it.hasNext()) {
        const auto m = it.next();
        const QString text = QTextDocumentFragment::fromHtml(m.captured(2)).toPlainText().simplified();
        if (!text.isEmpty())
            result.append({m.captured(1).toInt(), text});
    }
    return result;
}

QString plainText(LokDocument *doc)
{
    if (!doc)
        return {};
    QTemporaryDir dir;
    if (!dir.isValid())
        return {};
    const QString path = dir.filePath(QStringLiteral("text.txt"));
    if (!doc->saveAs(path, QStringLiteral("txt"), false))
        return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QString text = QString::fromUtf8(file.readAll());
    if (text.startsWith(QChar(0xFEFF)))
        text.remove(0, 1);
    return text;
}

QString exactParagraphPattern(const QString &text)
{
    static const QString special = QStringLiteral("\\^$.|?*+()[]{}");
    QString escaped;
    for (const QChar ch : text) {
        if (special.contains(ch))
            escaped += QLatin1Char('\\');
        escaped += ch;
    }
    return QLatin1Char('^') + escaped + QLatin1Char('$');
}

QByteArray searchArgs(const SearchOptions &options, SearchCommand command)
{
    // Values from LibreOffice's API: SvxSearchCmd, util::SearchFlags (LEV_RELAXED 0x10000,
    // NORM_WORD_ONLY 0x10), TransliterationFlags (IGNORE_CASE 0x100) and SearchAlgorithms2
    // (ABSOLUTE 1, REGEXP 2).
    const int flags = 0x10000 | (options.wholeWords ? 0x10 : 0);
    const int transliterate = options.matchCase ? 0 : 0x100;
    return UnoArgs::build({UnoArgs::string(QStringLiteral("SearchItem.SearchString"), options.text),
                           UnoArgs::string(QStringLiteral("SearchItem.ReplaceString"), options.replacement),
                           UnoArgs::boolean(QStringLiteral("SearchItem.Backward"), options.backward),
                           UnoArgs::longValue(QStringLiteral("SearchItem.Command"), int(command)),
                           UnoArgs::longValue(QStringLiteral("SearchItem.SearchFlags"), flags),
                           UnoArgs::longValue(QStringLiteral("SearchItem.TransliterateFlags"), transliterate),
                           UnoArgs::shortValue(QStringLiteral("SearchItem.AlgorithmType"), options.regularExpression ? 1 : 0),
                           UnoArgs::shortValue(QStringLiteral("SearchItem.AlgorithmType2"), options.regularExpression ? 2 : 1)});
}

void search(LokDocument *doc, const SearchOptions &options, SearchCommand command)
{
    if (!doc || options.text.isEmpty())
        return;
    doc->uno(".uno:ExecuteSearch", searchArgs(options, command));
}

void jumpToParagraph(LokDocument *doc, const QString &text, int occurrence)
{
    if (!doc || text.isEmpty())
        return;
    doc->uno(".uno:GoToStartOfDoc");
    const QByteArray search =
        UnoArgs::build({UnoArgs::string(QStringLiteral("SearchItem.SearchString"), exactParagraphPattern(text)),
                        UnoArgs::boolean(QStringLiteral("SearchItem.Backward"), false),
                        UnoArgs::longValue(QStringLiteral("SearchItem.Command"), 0),
                        UnoArgs::shortValue(QStringLiteral("SearchItem.AlgorithmType"), 1),
                        UnoArgs::shortValue(QStringLiteral("SearchItem.AlgorithmType2"), 2)});
    // Each search continues from the last match.
    for (int i = 0; i <= occurrence; ++i)
        doc->uno(".uno:ExecuteSearch", search);
    // Leave the cursor at the start of the heading rather than with it selected.
    doc->uno(".uno:GoToStartOfLine");
}
}

namespace LokCommands
{
namespace
{
bool opensDialog(const QJsonObject &item)
{
    const QString text = item.value(QStringLiteral("text")).toString().trimmed();
    if (text.endsWith(QStringLiteral("...")) || text.endsWith(QChar(0x2026)))
        return true;
    // Commands that need LibreOffice's own windows or comment sidebar.
    static const QStringList unsupported = {
        QStringLiteral(".uno:ContentControlProperties"), QStringLiteral(".uno:InsertAnnotation"),
        QStringLiteral(".uno:OpenLocalURL"),             QStringLiteral(".uno:SpellingAndGrammarDialog"),
        QStringLiteral(".uno:ThesaurusDialog"),          QStringLiteral(".uno:EditStyle"),
    };
    const QString command = item.value(QStringLiteral("command")).toString();
    const QString base = command.section(QLatin1Char('?'), 0, 0);
    return unsupported.contains(base) || base.endsWith(QStringLiteral("Dialog"));
}
}

QJsonArray cleanContextMenu(const QJsonArray &menu)
{
    QJsonArray out;
    for (const QJsonValue &v : menu) {
        QJsonObject item = v.toObject();
        const QString type = item.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("separator")) {
            // Never two in a row, never first.
            if (!out.isEmpty() && out.last().toObject().value(QStringLiteral("type")).toString() != QLatin1String("separator"))
                out.append(item);
            continue;
        }
        // The grammar menu opens with the checker's explanation, as an item that does nothing.
        if (item.value(QStringLiteral("command")).toString() == QLatin1String(".uno:None")) {
            item.insert(QStringLiteral("type"), QStringLiteral("info"));
            item.remove(QStringLiteral("command"));
            out.append(item);
            continue;
        }
        if (item.value(QStringLiteral("enabled")).toString() == QLatin1String("false") || opensDialog(item))
            continue;
        item.insert(QStringLiteral("text"), item.value(QStringLiteral("text")).toString().remove(QLatin1Char('~')));
        if (type == QLatin1String("menu")) {
            const QJsonArray sub = cleanContextMenu(item.value(QStringLiteral("menu")).toArray());
            if (sub.isEmpty())
                continue;
            item.insert(QStringLiteral("menu"), sub);
        }
        out.append(item);
    }
    while (!out.isEmpty() && out.last().toObject().value(QStringLiteral("type")).toString() == QLatin1String("separator"))
        out.removeLast();
    return out;
}

bool isSpellingMenu(const QJsonArray &menu)
{
    for (const QJsonValue &v : menu) {
        const QString command = v.toObject().value(QStringLiteral("command")).toString();
        if (command.startsWith(QStringLiteral(".uno:SpellCheckIgnoreAll")) && command.contains(QStringLiteral("Spelling")))
            return true;
    }
    return false;
}

void wordAtCursor(LokDocument *doc, const std::function<void(const QString &)> &done)
{
    if (!doc) {
        done(QString());
        return;
    }
    doc->uno(".uno:SelectWord");
    // Poll the selection until the command has run (it is queued on the engine's thread).
    auto tries = std::make_shared<int>(0);
    auto poll = std::make_shared<std::function<void()>>();
    *poll = [doc, done, tries, poll] {
        const QString word = QString::fromUtf8(doc->selection("text/plain;charset=utf-8")).trimmed();
        if (!word.isEmpty() || ++*tries > 40) {
            done(word);
            *poll = nullptr; // break the cycle
            return;
        }
        QTimer::singleShot(25, doc, *poll);
    };
    QTimer::singleShot(25, doc, *poll);
}

void replaceWordAtCursor(LokDocument *doc, const QString &replacement)
{
    if (!doc || replacement.isEmpty())
        return;
    // The thesaurus command replaces the word around the cursor, like Synonyms in the context menu.
    doc->uno(".uno:ThesaurusFromContext",
             UnoArgs::build({UnoArgs::string(QStringLiteral("WordReplace"), replacement)}));
}
}
