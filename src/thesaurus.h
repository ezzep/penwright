// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

/// Reads a MyThes thesaurus (th_en_US_v2.idx/.dat, the format LibreOffice uses).
/// The index is loaded on open(); entries are read from the data file on demand.
class Thesaurus
{
public:
    struct Meaning {
        QString partOfSpeech; ///< "noun", "verb", "adj", "adv", or empty
        QStringList synonyms; ///< with notes such as "(generic term)" removed
    };

    /// Opens the thesaurus given its .idx path, or finds the American English one.
    bool open(const QString &idxPath = QString());
    bool isOpen() const { return !m_index.isEmpty(); }
    QString path() const { return m_datPath; }

    /// Meanings of @p word. Tries the word as written, then lowercase.
    QVector<Meaning> lookup(const QString &word) const;

    /// Where the American English thesaurus is usually installed.
    static QString findDefault();

private:
    QString m_datPath;
    QHash<QString, qint64> m_index;
};
