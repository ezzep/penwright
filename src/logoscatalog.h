// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <optional>

#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>

/// Reading a Logos Bible Software library catalog and matching it against what is being written.
///
/// Logos keeps a SQLite catalog of the user's books at
/// <data>/LibraryCatalog/catalog.db, with one row per book in the Records table.
/// Only metadata is readable (title, authors, subjects, ...); the book text itself is
/// encrypted, so matching is by metadata alone. Penwright never opens Logos's own file:
/// it copies it to its cache first and reads the copy.
namespace Logos
{
/// One of the 66 books of the Protestant canon.
struct BibleBook {
    int number = 0;            ///< 1 (Genesis) to 66 (Revelation)
    QString name;              ///< "Matthew"
    QString logosAbbrev;       ///< Logos's reference abbreviation, "Mt"
    QStringList aliases;       ///< names and abbreviations people write, "Matt", "Mt", ...
};
const QVector<BibleBook> &bibleBooks();
/// The book for a name or abbreviation (case and a trailing period ignored), or nullptr.
const BibleBook *findBook(const QString &nameOrAbbrev);

/// A Bible reference found in text: "Matthew 5", "Mt 5:3-12", "1 Cor. 13:4".
struct Reference {
    const BibleBook *book = nullptr;
    int chapter = 0;
    int verse = 0;    ///< 0 when only a chapter was given
    int endVerse = 0; ///< 0 unless a verse range was given
    int position = 0; ///< where it starts in the scanned text

    /// "Matthew 5:3–12"
    QString display() const;
    /// Logos's form, "Bible.Mt5.3-12", for ref= in links.
    QString logosRef() const;
};
/// All references in @p text, in order. Needs a chapter number: a bare "Mark" or "Job" is not one.
QVector<Reference> findReferences(const QString &text);

/// What the writing is about: Bible books mentioned, most first, each with its first reference.
struct Topic {
    Reference reference; ///< first mention of the book (chapter, maybe verse)
    int mentions = 0;
};
/// The books referred to in @p text, ranked by how often they are referred to.
/// When @p cursorPosition is given, the book of the reference nearest before it comes first.
QVector<Topic> topicsOf(const QString &text, int cursorPosition = -1);

/// One book in the user's Logos library.
struct Resource {
    QString id;          ///< "LLS:NICNTMT"
    QString title;       ///< the user's own title if they set one
    QString abbreviatedTitle;
    QString authors;
    QString subjects;
    QString series;
    QString type;        ///< e.g. "text.monograph.commentary.bible"
    QString description;
    QString date;

    bool isCommentary() const;
};

/// A resource that matched, with why it matched.
struct Match {
    const Resource *resource = nullptr;
    int score = 0;
    QString reason; ///< "Commentary on Matthew", "Subject: Matthew", "Title"
};

class Catalog
{
public:
    /// Reads @p catalogPath (a catalog.db). Copies it, with its -wal journal if there is
    /// one, to @p workDir first, so Logos's own file is only ever read as a plain file.
    /// An empty @p workDir uses a temporary directory.
    bool load(const QString &catalogPath, const QString &workDir = {}, QString *error = nullptr);
    const QVector<Resource> &resources() const { return m_resources; }
    bool isEmpty() const { return m_resources.isEmpty(); }
    QString path() const { return m_path; }

    /// Books about @p book: commentaries first, then other books whose title or subjects name it.
    QVector<Match> matchBook(const BibleBook &book, int limit = 50) const;
    /// Books whose title, authors, subjects or series contain every word of @p query.
    /// A query that is a Bible reference ("Mt 5") searches for that book.
    QVector<Match> search(const QString &query, int limit = 50) const;

private:
    QVector<Resource> m_resources;
    QString m_path;
};

/// The ref.ly link that opens @p resourceId in Logos, at @p reference when it has one.
QUrl linkFor(const QString &resourceId, const Reference *reference = nullptr);

/// The logosres: link that the Logos program itself takes on its command line
/// ("logosres:esv;ref=Bible.Mt5.3"), for opening books without a web browser.
QString appLinkFor(const QString &resourceId, const Reference *reference = nullptr);

/// The Logos program under Wine that a catalog.db belongs to.
struct LogosApp {
    QString wine;   ///< the Wine to run it with (the installer's own Wine when it has one); empty on Windows
    QString prefix; ///< the Wine prefix (the folder holding drive_c)
    QString exe;    ///< Logos.exe (or Verbum.exe) inside the prefix
    /// The command that opens @p link in Logos; WINEPREFIX must be set to prefix.
    QStringList command(const QString &link) const
    {
        if (wine.isEmpty())
            return {exe, link};
        return {wine, exe, link};
    }
};
/// Finds Logos.exe and the Wine to run it with from the path of its catalog.db.
/// @p pathWine is the Wine on PATH, used when the install has no Wine of its own.
std::optional<LogosApp> findApp(const QString &catalogPath, const QString &pathWine);

/// catalog.db files found in the usual Wine prefixes, newest first. @p home is for tests.
QStringList findCatalogs(const QString &home = {});
}
