// SPDX-License-Identifier: GPL-3.0-or-later
#include "logoscatalog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <algorithm>
#include <memory>
#include <sqlite3.h>

namespace Logos
{
namespace
{
struct BookSpec {
    const char *name;
    const char *abbrev;
    const char *aliases; // '|'-separated; numbered books list the name without its number
    int ordinal;         // 1, 2, 3 for numbered books, else 0
};

// Logos's own reference abbreviations (as in "Bible.Mt5.3").
const BookSpec kBooks[] = {
    {"Genesis", "Ge", "Genesis|Gen|Gn|Ge", 0},
    {"Exodus", "Ex", "Exodus|Exod|Exo|Ex", 0},
    {"Leviticus", "Le", "Leviticus|Lev|Lv", 0},
    {"Numbers", "Nu", "Numbers|Num|Nm", 0},
    {"Deuteronomy", "Dt", "Deuteronomy|Deut|Dt", 0},
    {"Joshua", "Jos", "Joshua|Josh", 0},
    {"Judges", "Jdg", "Judges|Judg|Jdg", 0},
    {"Ruth", "Ru", "Ruth|Ru", 0},
    {"1 Samuel", "1Sa", "Samuel|Sam|Sa", 1},
    {"2 Samuel", "2Sa", "Samuel|Sam|Sa", 2},
    {"1 Kings", "1Ki", "Kings|Kgs|Ki", 1},
    {"2 Kings", "2Ki", "Kings|Kgs|Ki", 2},
    {"1 Chronicles", "1Ch", "Chronicles|Chron|Chr|Ch", 1},
    {"2 Chronicles", "2Ch", "Chronicles|Chron|Chr|Ch", 2},
    {"Ezra", "Ezr", "Ezra|Ezr", 0},
    {"Nehemiah", "Ne", "Nehemiah|Neh", 0},
    {"Esther", "Es", "Esther|Esth|Est", 0},
    {"Job", "Job", "Job", 0},
    {"Psalms", "Ps", "Psalms|Psalm|Pss|Psa|Ps", 0},
    {"Proverbs", "Pr", "Proverbs|Prov|Prv|Pr", 0},
    {"Ecclesiastes", "Ec", "Ecclesiastes|Eccl|Eccles|Qoheleth|Ec", 0},
    {"Song of Songs", "So", "Song of Songs|Song of Solomon|Song|Canticles|Song of Sol", 0},
    {"Isaiah", "Is", "Isaiah|Isa", 0},
    {"Jeremiah", "Je", "Jeremiah|Jer", 0},
    {"Lamentations", "La", "Lamentations|Lam", 0},
    {"Ezekiel", "Eze", "Ezekiel|Ezek|Eze", 0},
    {"Daniel", "Da", "Daniel|Dan", 0},
    {"Hosea", "Ho", "Hosea|Hos", 0},
    {"Joel", "Joe", "Joel", 0},
    {"Amos", "Am", "Amos", 0},
    {"Obadiah", "Ob", "Obadiah|Obad|Ob", 0},
    {"Jonah", "Jon", "Jonah|Jon", 0},
    {"Micah", "Mic", "Micah|Mic", 0},
    {"Nahum", "Na", "Nahum|Nah", 0},
    {"Habakkuk", "Hab", "Habakkuk|Hab", 0},
    {"Zephaniah", "Zep", "Zephaniah|Zeph|Zep", 0},
    {"Haggai", "Hag", "Haggai|Hag", 0},
    {"Zechariah", "Zec", "Zechariah|Zech|Zec", 0},
    {"Malachi", "Mal", "Malachi|Mal", 0},
    {"Matthew", "Mt", "Matthew|Matt|Mat|Mt", 0},
    {"Mark", "Mk", "Mark|Mk|Mrk", 0},
    {"Luke", "Lk", "Luke|Lk", 0},
    {"John", "Jn", "John|Jn|Jhn", 0},
    {"Acts", "Ac", "Acts|Ac", 0},
    {"Romans", "Ro", "Romans|Rom|Ro", 0},
    {"1 Corinthians", "1Co", "Corinthians|Cor|Co", 1},
    {"2 Corinthians", "2Co", "Corinthians|Cor|Co", 2},
    {"Galatians", "Ga", "Galatians|Gal", 0},
    {"Ephesians", "Eph", "Ephesians|Eph", 0},
    {"Philippians", "Php", "Philippians|Phil|Php", 0},
    {"Colossians", "Col", "Colossians|Col", 0},
    {"1 Thessalonians", "1Th", "Thessalonians|Thess|Th", 1},
    {"2 Thessalonians", "2Th", "Thessalonians|Thess|Th", 2},
    {"1 Timothy", "1Ti", "Timothy|Tim|Ti", 1},
    {"2 Timothy", "2Ti", "Timothy|Tim|Ti", 2},
    {"Titus", "Tt", "Titus|Tit", 0},
    {"Philemon", "Phm", "Philemon|Philem|Phlm|Phm", 0},
    {"Hebrews", "Heb", "Hebrews|Heb", 0},
    {"James", "Jas", "James|Jas", 0},
    {"1 Peter", "1Pe", "Peter|Pet|Pe", 1},
    {"2 Peter", "2Pe", "Peter|Pet|Pe", 2},
    {"1 John", "1Jn", "John|Jn", 1},
    {"2 John", "2Jn", "John|Jn", 2},
    {"3 John", "3Jn", "John|Jn", 3},
    {"Jude", "Jud", "Jude", 0},
    {"Revelation", "Re", "Revelation|Rev|Apocalypse|Rv", 0},
};

// Book names that are also people's names: in a title they count only where they read as
// the Bible book ("The Gospel of John", "John 1-11"), not "John Calvin" or "Sermons of John Owen".
bool isPersonalName(const QString &name)
{
    static const QStringList names = {
        QStringLiteral("John"),   QStringLiteral("Mark"),   QStringLiteral("Luke"),  QStringLiteral("Ruth"),
        QStringLiteral("James"),  QStringLiteral("Jude"),   QStringLiteral("Daniel"), QStringLiteral("Joel"),
        QStringLiteral("Amos"),   QStringLiteral("Jonah"),  QStringLiteral("Micah"), QStringLiteral("Esther"),
        QStringLiteral("Samuel"), QStringLiteral("Timothy"), QStringLiteral("Titus"), QStringLiteral("Peter"),
        QStringLiteral("Job"),    QStringLiteral("Ezra"),   QStringLiteral("Matthew"), QStringLiteral("Joshua"),
        QStringLiteral("Hosea"),  QStringLiteral("Nahum"),  QStringLiteral("Malachi"), QStringLiteral("Philemon"),
        QStringLiteral("Nehemiah"), QStringLiteral("Isaiah"), QStringLiteral("Jeremiah"), QStringLiteral("Ezekiel"),
        QStringLiteral("Zechariah"), QStringLiteral("Obadiah"), QStringLiteral("Habakkuk"), QStringLiteral("Haggai"),
        QStringLiteral("Zephaniah"), QStringLiteral("Acts"),
    };
    return names.contains(name);
}

QStringList ordinalForms(int ordinal)
{
    switch (ordinal) {
    case 1:
        return {QStringLiteral("1"), QStringLiteral("1st"), QStringLiteral("I"), QStringLiteral("First")};
    case 2:
        return {QStringLiteral("2"), QStringLiteral("2nd"), QStringLiteral("II"), QStringLiteral("Second")};
    case 3:
        return {QStringLiteral("3"), QStringLiteral("3rd"), QStringLiteral("III"), QStringLiteral("Third")};
    }
    return {};
}

QString normalize(QString s)
{
    s = s.simplified();
    if (s.endsWith(QLatin1Char('.')))
        s.chop(1);
    s.remove(QLatin1Char(' '));
    return s.toLower();
}

/// Names of the book as they appear in book titles and subjects: full names only, no abbreviations.
QStringList titleNames(const BibleBook &book)
{
    const BookSpec &spec = kBooks[book.number - 1];
    QStringList names;
    const QStringList parts = QString::fromLatin1(spec.aliases).split(QLatin1Char('|'));
    // Full names: the first alias, plus the alternatives for a few books.
    QStringList base = {parts.first()};
    if (book.number == 19)
        base << QStringLiteral("Psalm");
    if (book.number == 22)
        base << QStringLiteral("Song of Solomon") << QStringLiteral("Canticles");
    if (book.number == 21)
        base << QStringLiteral("Qoheleth");
    if (book.number == 66)
        base << QStringLiteral("Apocalypse");
    if (!spec.ordinal)
        return base;
    for (const QString &ord : ordinalForms(spec.ordinal))
        for (const QString &b : base)
            names << ord + QLatin1Char(' ') + b;
    return names;
}

QRegularExpression referenceRegex()
{
    // Every written form of every book, longest first so "Song of Songs" beats "Song".
    QStringList forms;
    for (const BibleBook &book : bibleBooks())
        forms << book.aliases;
    forms.removeDuplicates();
    std::sort(forms.begin(), forms.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
    QStringList escaped;
    for (const QString &f : forms) {
        QString e = QRegularExpression::escape(f);
        e.replace(QStringLiteral("\\ "), QStringLiteral("\\s+"));
        escaped << e;
    }
    return QRegularExpression(QStringLiteral("(?<![\\w])(") + escaped.join(QLatin1Char('|'))
                              + QStringLiteral(")\\.?\\s*(\\d{1,3})(?:\\s*[:.]\\s*(\\d{1,3})(?:\\s*[-–]\\s*(\\d{1,3}))?)?(?![\\w:])"));
}

bool containsWord(const QString &haystack, const QString &word)
{
    int from = 0;
    while ((from = haystack.indexOf(word, from, Qt::CaseInsensitive)) >= 0) {
        const int end = from + word.size();
        const bool startOk = from == 0 || !haystack.at(from - 1).isLetterOrNumber();
        const bool endOk = end >= haystack.size() || !haystack.at(end).isLetterOrNumber();
        if (startOk && endOk)
            return true;
        from = end;
    }
    return false;
}

/// True when @p title names @p book as a Bible book.
bool titleNamesBook(const QString &title, const BibleBook &book)
{
    const BookSpec &spec = kBooks[book.number - 1];
    for (const QString &name : titleNames(book)) {
        int from = 0;
        while ((from = title.indexOf(name, from, Qt::CaseSensitive)) >= 0) {
            const int end = from + name.size();
            const bool startOk = from == 0 || !title.at(from - 1).isLetterOrNumber();
            const bool endOk = end >= title.size() || !title.at(end).isLetterOrNumber();
            const QString before = title.left(from);
            const QString after = title.mid(end);
            from = end;
            if (!startOk || !endOk)
                continue;
            // "1 John" is not "John"; "First Peter" is not "Peter".
            if (!spec.ordinal) {
                static const QRegularExpression ordinalBefore(
                    QStringLiteral("(?:\\b(?:[123]|I{1,3}|1st|2nd|3rd|First|Second|Third))\\s*$"));
                if (ordinalBefore.match(before).hasMatch())
                    continue;
            }
            // "The Epistles of John" are 1-3 John, not the Gospel.
            static const QRegularExpression lettersOf(QStringLiteral("\\b(?:Epistles?|Letters?)\\s+of\\s+$"),
                                                      QRegularExpression::CaseInsensitiveOption);
            if (!spec.ordinal && (book.number == 43) && lettersOf.match(before).hasMatch())
                continue;
            const QString bare = QString::fromLatin1(spec.aliases).section(QLatin1Char('|'), 0, 0);
            if (isPersonalName(bare)) {
                // "John Calvin", "John and Charles Wesley": followed by another name.
                static const QRegularExpression nameAfter(QStringLiteral("^\\s+(?:[A-Z][a-z]|and\\s+[A-Z])"));
                // "Elton John", "Sermons of St. John": a name or saint before it.
                static const QRegularExpression nameBefore(QStringLiteral("(?:[A-Z][a-z]+|St\\.?|Saint)\\s+$"));
                static const QRegularExpression bookContextBefore(
                    QStringLiteral("(?:Gospel|Book|Epistles?|Letters?|Commentary|Studies|Study|Notes)\\s+(?:of|on|to)\\s+$|"
                                   "\\b(?:on|to|in|of|through)\\s+$|^\\s*$|[:\\-–—(]\\s*$|"
                                   "according\\s+to\\s+(?:St\\.?|Saint)\\s+$"));
                if (nameAfter.match(after).hasMatch())
                    continue;
                if (nameBefore.match(before).hasMatch() && !bookContextBefore.match(before).hasMatch())
                    continue;
                // "Sermons of John Owen" was ruled out above; "Life of Peter" stays ambiguous, so
                // books about a person named in the title only count with a Bible-like word.
                static const QRegularExpression biography(QStringLiteral("\\b(?:Life|Lives|Biography|Memoir)\\b"),
                                                          QRegularExpression::CaseInsensitiveOption);
                if (biography.match(title).hasMatch())
                    continue;
            }
            return true;
        }
    }
    return false;
}

/// True when one of the "; "- or newline-separated subjects names @p book as a Bible book.
bool subjectsNameBook(const QString &subjects, const BibleBook &book)
{
    static const QRegularExpression separators(QStringLiteral("[;\\n\\r|]"));
    for (const QString &subject : subjects.split(separators, Qt::SkipEmptyParts)) {
        if (!subject.contains(QLatin1String("Bible"), Qt::CaseInsensitive))
            continue;
        if (titleNamesBook(subject, book))
            return true;
    }
    return false;
}

QString columnText(sqlite3_stmt *stmt, int column)
{
    if (column < 0)
        return {};
    const auto *text = reinterpret_cast<const char *>(sqlite3_column_text(stmt, column));
    return text ? QString::fromUtf8(text).trimmed() : QString();
}
}

const QVector<BibleBook> &bibleBooks()
{
    static const QVector<BibleBook> books = [] {
        QVector<BibleBook> list;
        int number = 1;
        for (const BookSpec &spec : kBooks) {
            BibleBook book;
            book.number = number++;
            book.name = QString::fromLatin1(spec.name);
            book.logosAbbrev = QString::fromLatin1(spec.abbrev);
            const QStringList parts = QString::fromLatin1(spec.aliases).split(QLatin1Char('|'));
            if (spec.ordinal) {
                for (const QString &ord : ordinalForms(spec.ordinal))
                    for (const QString &part : parts) {
                        book.aliases << ord + QLatin1Char(' ') + part;
                        if (ord.at(0).isDigit())
                            book.aliases << ord + part; // "1Cor", "1Jn"
                    }
            } else {
                book.aliases = parts;
            }
            list.append(book);
        }
        return list;
    }();
    return books;
}

const BibleBook *findBook(const QString &nameOrAbbrev)
{
    static const QHash<QString, int> index = [] {
        QHash<QString, int> h;
        const auto &books = bibleBooks();
        for (int i = 0; i < books.size(); ++i) {
            h.insert(normalize(books[i].name), i);
            h.insert(normalize(books[i].logosAbbrev), i);
            for (const QString &a : books[i].aliases)
                h.insert(normalize(a), i);
        }
        return h;
    }();
    const auto it = index.constFind(normalize(nameOrAbbrev));
    return it == index.constEnd() ? nullptr : &bibleBooks().at(*it);
}

QString Reference::display() const
{
    if (!book)
        return {};
    QString s = book->name + QLatin1Char(' ') + QString::number(chapter);
    if (verse) {
        s += QLatin1Char(':') + QString::number(verse);
        if (endVerse)
            s += QChar(0x2013) + QString::number(endVerse);
    }
    return s;
}

QString Reference::logosRef() const
{
    if (!book)
        return {};
    QString s = QStringLiteral("Bible.") + book->logosAbbrev + QString::number(chapter);
    if (verse) {
        s += QLatin1Char('.') + QString::number(verse);
        if (endVerse)
            s += QLatin1Char('-') + QString::number(endVerse);
    }
    return s;
}

QVector<Reference> findReferences(const QString &text)
{
    static const QRegularExpression re = referenceRegex();
    QVector<Reference> refs;
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        QString written = m.captured(1);
        written.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
        const BibleBook *book = findBook(written);
        if (!book)
            continue;
        // Lower-case "mark 4" or "acts 2" is ordinary prose more often than a reference.
        if (!written.at(0).isUpper() && !written.at(0).isDigit())
            continue;
        Reference r;
        r.book = book;
        r.chapter = m.captured(2).toInt();
        r.verse = m.captured(3).toInt();
        r.endVerse = m.captured(4).toInt();
        r.position = int(m.capturedStart());
        if (r.chapter <= 0 || r.chapter > 150 || (r.endVerse && r.endVerse <= r.verse))
            r.endVerse = 0;
        if (r.chapter <= 0 || r.chapter > 150)
            continue;
        refs.append(r);
    }
    return refs;
}

QVector<Topic> topicsOf(const QString &text, int cursorPosition)
{
    const QVector<Reference> refs = findReferences(text);
    QVector<Topic> topics;
    QHash<int, int> byBook; // book number -> index in topics
    const Reference *nearest = nullptr;
    for (const Reference &r : refs) {
        if (cursorPosition >= 0 && r.position <= cursorPosition)
            nearest = &r;
        auto it = byBook.constFind(r.book->number);
        if (it == byBook.constEnd()) {
            byBook.insert(r.book->number, int(topics.size()));
            topics.append({r, 1});
        } else {
            ++topics[*it].mentions;
        }
    }
    std::stable_sort(topics.begin(), topics.end(), [](const Topic &a, const Topic &b) { return a.mentions > b.mentions; });
    if (nearest) {
        auto it = std::find_if(topics.begin(), topics.end(), [&](const Topic &t) { return t.reference.book == nearest->book; });
        if (it != topics.end()) {
            Topic t = *it;
            t.reference = *nearest;
            topics.erase(it);
            topics.prepend(t);
        }
    }
    return topics;
}

bool Resource::isCommentary() const
{
    return type.contains(QLatin1String("commentary"), Qt::CaseInsensitive)
        || subjects.contains(QLatin1String("Commentaries"), Qt::CaseInsensitive)
        || title.contains(QLatin1String("Commentary"), Qt::CaseInsensitive)
        || series.contains(QLatin1String("Commentary"), Qt::CaseInsensitive);
}

bool Catalog::load(const QString &catalogPath, const QString &workDir, QString *error)
{
    auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    if (!QFileInfo(catalogPath).isFile())
        return fail(QStringLiteral("No catalog at %1").arg(catalogPath));

    std::unique_ptr<QTemporaryDir> temp;
    QString dir = workDir;
    if (dir.isEmpty()) {
        temp = std::make_unique<QTemporaryDir>();
        if (!temp->isValid())
            return fail(QStringLiteral("Could not make a temporary folder"));
        dir = temp->path();
    }
    QDir().mkpath(dir);
    const QString copy = QDir(dir).filePath(QStringLiteral("catalog.db"));
    for (const QString &suffix : {QString(), QStringLiteral("-wal"), QStringLiteral("-shm"), QStringLiteral("-journal")})
        QFile::remove(copy + suffix);
    if (!QFile::copy(catalogPath, copy))
        return fail(QStringLiteral("Could not copy %1").arg(catalogPath));
    // Logos may have changes in its write-ahead log that are not in the main file yet.
    if (QFileInfo::exists(catalogPath + QStringLiteral("-wal")))
        QFile::copy(catalogPath + QStringLiteral("-wal"), copy + QStringLiteral("-wal"));
    QFile(copy).setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    QFile(copy + QStringLiteral("-wal")).setPermissions(QFile::ReadOwner | QFile::WriteOwner);

    sqlite3 *db = nullptr;
    // Read-write on our own copy, so SQLite can replay the copied journal.
    if (sqlite3_open_v2(copy.toUtf8().constData(), &db, SQLITE_OPEN_READWRITE, nullptr) != SQLITE_OK) {
        const QString message = db ? QString::fromUtf8(sqlite3_errmsg(db)) : QString();
        sqlite3_close(db);
        return fail(QStringLiteral("Could not open the catalog: %1").arg(message));
    }
    std::unique_ptr<sqlite3, int (*)(sqlite3 *)> guard(db, sqlite3_close);

    // The Records table's columns differ between Logos versions, so pick them by name.
    QHash<QString, int> columnIndex;
    QStringList columns;
    {
        sqlite3_stmt *info = nullptr;
        if (sqlite3_prepare_v2(db, "PRAGMA table_info(Records)", -1, &info, nullptr) != SQLITE_OK)
            return fail(QStringLiteral("Not a Logos catalog: %1").arg(QString::fromUtf8(sqlite3_errmsg(db))));
        while (sqlite3_step(info) == SQLITE_ROW)
            columns << columnText(info, 1);
        sqlite3_finalize(info);
    }
    if (columns.isEmpty())
        return fail(QStringLiteral("Not a Logos catalog: it has no Records table"));
    auto find = [&](std::initializer_list<const char *> wanted) -> QString {
        for (const char *w : wanted)
            for (const QString &c : columns)
                if (c.compare(QLatin1String(w), Qt::CaseInsensitive) == 0)
                    return c;
        return {};
    };
    const QString idCol = find({"ResourceId", "ResourceID", "Id"});
    const QString titleCol = find({"Title"});
    if (idCol.isEmpty() || titleCol.isEmpty())
        return fail(QStringLiteral("Not a Logos catalog: Records has no ResourceId or Title"));
    const QStringList wanted = {
        idCol,
        titleCol,
        find({"UserTitle"}),
        find({"AbbreviatedTitle", "AbbrevTitle"}),
        find({"UserAbbreviatedTitle"}),
        find({"Authors", "Author", "AuthorsSort"}),
        find({"Subjects", "Subject"}),
        find({"SeriesNames", "Series", "SeriesName"}),
        find({"Type", "ResourceType", "DataType"}),
        find({"Description", "Abstract"}),
        find({"PublicationDate", "Date", "PublishedDate"}),
    };
    QStringList select;
    for (const QString &c : wanted)
        select << (c.isEmpty() ? QStringLiteral("NULL") : QLatin1Char('"') + c + QLatin1Char('"'));
    const QByteArray sql = QStringLiteral("SELECT %1 FROM Records").arg(select.join(QStringLiteral(", "))).toUtf8();
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql.constData(), -1, &stmt, nullptr) != SQLITE_OK)
        return fail(QStringLiteral("Could not read the catalog: %1").arg(QString::fromUtf8(sqlite3_errmsg(db))));

    QVector<Resource> resources;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Resource r;
        r.id = columnText(stmt, 0);
        r.title = columnText(stmt, 2);
        if (r.title.isEmpty())
            r.title = columnText(stmt, 1);
        r.abbreviatedTitle = columnText(stmt, 4);
        if (r.abbreviatedTitle.isEmpty())
            r.abbreviatedTitle = columnText(stmt, 3);
        r.authors = columnText(stmt, 5);
        r.subjects = columnText(stmt, 6);
        r.series = columnText(stmt, 7);
        r.type = columnText(stmt, 8);
        r.description = columnText(stmt, 9);
        r.date = columnText(stmt, 10);
        if (!r.id.isEmpty() && !r.title.isEmpty())
            resources.append(r);
    }
    sqlite3_finalize(stmt);
    guard.reset();
    for (const QString &suffix : {QString(), QStringLiteral("-wal"), QStringLiteral("-shm")})
        QFile::remove(copy + suffix);

    std::sort(resources.begin(), resources.end(),
              [](const Resource &a, const Resource &b) { return a.title.localeAwareCompare(b.title) < 0; });
    m_resources = resources;
    m_path = catalogPath;
    return true;
}

QVector<Match> Catalog::matchBook(const BibleBook &book, int limit) const
{
    QVector<Match> matches;
    for (const Resource &r : m_resources) {
        int score = 0;
        QString reason;
        const bool inTitle = titleNamesBook(r.title, book) || titleNamesBook(r.abbreviatedTitle, book);
        const bool inSubjects = subjectsNameBook(r.subjects, book);
        if (!inTitle && !inSubjects)
            continue;
        score += inTitle ? 10 : 0;
        score += inSubjects ? 6 : 0;
        if (r.isCommentary()) {
            score += 8;
            reason = QStringLiteral("Commentary on %1").arg(book.name);
        } else {
            reason = inTitle ? QStringLiteral("Title names %1").arg(book.name)
                             : QStringLiteral("Subject: %1").arg(book.name);
        }
        // Whole Bibles name every book in their subjects; they are not about this one.
        if (r.type.startsWith(QLatin1String("text.monograph.bible"), Qt::CaseInsensitive)
            || r.type.compare(QLatin1String("Bible"), Qt::CaseInsensitive) == 0)
            score -= 12;
        if (score > 0)
            matches.append({&r, score, reason});
    }
    std::stable_sort(matches.begin(), matches.end(), [](const Match &a, const Match &b) { return a.score > b.score; });
    if (limit > 0 && matches.size() > limit)
        matches.resize(limit);
    return matches;
}

QVector<Match> Catalog::search(const QString &query, int limit) const
{
    const QString q = query.simplified();
    if (q.isEmpty())
        return {};
    const QVector<Reference> refs = findReferences(q);
    if (!refs.isEmpty() && refs.first().position == 0)
        return matchBook(*refs.first().book, limit);
    if (const BibleBook *book = findBook(q))
        return matchBook(*book, limit);

    const QStringList words = q.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QVector<Match> matches;
    for (const Resource &r : m_resources) {
        const QString all = r.title + QLatin1Char(' ') + r.abbreviatedTitle + QLatin1Char(' ') + r.authors
            + QLatin1Char(' ') + r.subjects + QLatin1Char(' ') + r.series;
        bool every = true;
        int score = 0;
        for (const QString &w : words) {
            if (!all.contains(w, Qt::CaseInsensitive)) {
                every = false;
                break;
            }
            score += containsWord(r.title, w) ? 4 : r.title.contains(w, Qt::CaseInsensitive) ? 3
                : r.authors.contains(w, Qt::CaseInsensitive)                                ? 2
                                                                                            : 1;
        }
        if (!every)
            continue;
        QString reason;
        if (r.title.contains(words.first(), Qt::CaseInsensitive))
            reason = QStringLiteral("Title");
        else if (r.authors.contains(words.first(), Qt::CaseInsensitive))
            reason = QStringLiteral("Author");
        else if (r.subjects.contains(words.first(), Qt::CaseInsensitive))
            reason = QStringLiteral("Subject");
        else
            reason = QStringLiteral("Series");
        matches.append({&r, score, reason});
    }
    std::stable_sort(matches.begin(), matches.end(), [](const Match &a, const Match &b) { return a.score > b.score; });
    if (limit > 0 && matches.size() > limit)
        matches.resize(limit);
    return matches;
}

QUrl linkFor(const QString &resourceId, const Reference *reference)
{
    // ref.ly/logosres/<id> opens a book; the "LLS:" prefix of most ids is left out.
    QString id = resourceId;
    if (id.startsWith(QLatin1String("LLS:"), Qt::CaseInsensitive))
        id = id.mid(4);
    QUrl url(QStringLiteral("https://ref.ly/logosres/"));
    url.setPath(QStringLiteral("/logosres/") + id);
    if (reference && reference->book) {
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("ref"), reference->logosRef());
        url.setQuery(query);
    }
    return url;
}

QString appLinkFor(const QString &resourceId, const Reference *reference)
{
    // Same id as the ref.ly link: ref.ly/logosres/<id>?ref=<r> is logosres:<id>;ref=<r>.
    QString id = resourceId;
    if (id.startsWith(QLatin1String("LLS:"), Qt::CaseInsensitive))
        id = id.mid(4);
    QString link = QStringLiteral("logosres:") + id;
    if (reference && reference->book)
        link += QStringLiteral(";ref=") + reference->logosRef();
    return link;
}

std::optional<LogosApp> findApp(const QString &catalogPath, const QString &pathWine)
{
#ifdef Q_OS_WIN
    // Native Logos: %LOCALAPPDATA%\Logos\Data\<account>\LibraryCatalog\catalog.db, with
    // Logos.exe in %LOCALAPPDATA%\Logos. No Wine needed.
    Q_UNUSED(pathWine)
    QDir winAppDir = QFileInfo(QFileInfo(catalogPath).absoluteFilePath()).absoluteDir();
    for (int i = 0; i < 3; ++i)
        if (!winAppDir.cdUp())
            return std::nullopt;
    for (const QString &name : {winAppDir.dirName() + QStringLiteral(".exe"), QStringLiteral("Logos.exe"), QStringLiteral("Verbum.exe")}) {
        if (QFileInfo(winAppDir.filePath(name)).isFile()) {
            LogosApp app;
            app.exe = QDir::toNativeSeparators(winAppDir.filePath(name));
            return app;
        }
    }
    return std::nullopt;
#endif
    // .../<prefix>/drive_c/users/<user>/AppData/Local/<Logos>/Data/<account>/LibraryCatalog/catalog.db
    const QString path = QFileInfo(catalogPath).absoluteFilePath();
    const int driveC = path.indexOf(QLatin1String("/drive_c/"));
    if (driveC < 0)
        return std::nullopt;
    QDir appDir = QFileInfo(path).absoluteDir(); // LibraryCatalog
    for (int i = 0; i < 3; ++i)                    // <account>, Data, <Logos>
        if (!appDir.cdUp())
            return std::nullopt;
    LogosApp app;
    app.prefix = path.left(driveC);
    for (const QString &name : {appDir.dirName() + QStringLiteral(".exe"), QStringLiteral("Logos.exe"), QStringLiteral("Verbum.exe")}) {
        if (QFileInfo(appDir.filePath(name)).isFile()) {
            app.exe = appDir.filePath(name);
            break;
        }
    }
    if (app.exe.isEmpty())
        return std::nullopt;
    // The FaithLife Community installer keeps its own Wine next to the prefix
    // (<data>/bin/wine beside <data>/wine64_bottle). Running another Wine on that prefix
    // could upgrade it, so use the installer's whenever it's there.
    const QFileInfo own(QFileInfo(app.prefix).absolutePath() + QStringLiteral("/bin/wine"));
    if (own.exists() && own.isExecutable())
        app.wine = own.absoluteFilePath();
    else
        app.wine = pathWine;
    if (app.wine.isEmpty())
        return std::nullopt;
    return app;
}

QStringList findCatalogs(const QString &homeDir)
{
    const QString home = homeDir.isEmpty() ? QDir::homePath() : homeDir;
    // Wine prefixes where Logos is usually installed: plain Wine, the Linux installer
    // from the FaithLife Community (~/LogosBible10/data/wine64_bottle, or in newer versions
    // ~/.local/share/FaithLife-Community/oudedetai/data/wine64_bottle), Bottles and Lutris.
    QStringList prefixes;
    if (homeDir.isEmpty()) {
        const QString env = qEnvironmentVariable("WINEPREFIX");
        if (!env.isEmpty())
            prefixes << env;
    }
    prefixes << home + QStringLiteral("/.wine");
    const QStringList prefixParents = {
        home,                                                          // ~/LogosBible10/data/wine64_bottle
        home + QStringLiteral("/.local/share/wineprefixes"),
        home + QStringLiteral("/.local/share/FaithLife-Community"),   // oudedetai/data/wine64_bottle
        home + QStringLiteral("/.local/share/bottles/bottles"),
        home + QStringLiteral("/.var/app/com.usebottles.bottles/data/bottles/bottles"),
        home + QStringLiteral("/Games"),
    };
    for (const QString &parent : prefixParents) {
        const QDir dir(parent);
        for (const QString &sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden)) {
            const QString path = dir.filePath(sub);
            if (QFileInfo::exists(path + QStringLiteral("/drive_c")))
                prefixes << path;
            for (const QString &inner : {QStringLiteral("/data/wine64_bottle"), QStringLiteral("/data/wine_bottle")})
                if (QFileInfo::exists(path + inner + QStringLiteral("/drive_c")))
                    prefixes << path + inner;
        }
    }
    prefixes.removeDuplicates();

    QFileInfoList found;
#ifdef Q_OS_WIN
    // Logos installed on Windows itself.
    if (homeDir.isEmpty()) {
        const QString local = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation); // %LOCALAPPDATA%
        for (const QString &app : {QStringLiteral("Logos"), QStringLiteral("Logos4"), QStringLiteral("Verbum")}) {
            const QDir data(local + QLatin1Char('/') + app + QStringLiteral("/Data"));
            for (const QString &account : data.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                const QFileInfo db(data.filePath(account) + QStringLiteral("/LibraryCatalog/catalog.db"));
                if (db.isFile())
                    found << db;
            }
        }
    }
#endif
    for (const QString &prefix : prefixes) {
        const QDir users(prefix + QStringLiteral("/drive_c/users"));
        for (const QString &user : users.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            for (const QString &appData : {QStringLiteral("/AppData/Local/"),
                                           QStringLiteral("/Local Settings/Application Data/")}) {
                for (const QString &app : {QStringLiteral("Logos"), QStringLiteral("Logos4"), QStringLiteral("Verbum")}) {
                    const QDir data(users.filePath(user) + appData + app + QStringLiteral("/Data"));
                    for (const QString &account : data.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                        const QFileInfo db(data.filePath(account) + QStringLiteral("/LibraryCatalog/catalog.db"));
                        if (db.isFile())
                            found << db;
                    }
                }
            }
        }
    }
    // Logos for Mac keeps its data in ~/Library/Application Support/Logos4/Data/<account>.
    for (const QString &app : {QStringLiteral("Logos4"), QStringLiteral("Verbum")}) {
        const QDir data(home + QStringLiteral("/Library/Application Support/") + app + QStringLiteral("/Data"));
        for (const QString &account : data.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QFileInfo db(data.filePath(account) + QStringLiteral("/LibraryCatalog/catalog.db"));
            if (db.isFile())
                found << db;
        }
    }
    std::sort(found.begin(), found.end(),
              [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() > b.lastModified(); });
    QStringList paths;
    for (const QFileInfo &fi : found)
        paths << fi.absoluteFilePath();
    paths.removeDuplicates();
    return paths;
}
}
