// SPDX-License-Identifier: GPL-3.0-or-later
#include "thesaurus.h"
#include "lokengine.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

QString Thesaurus::findDefault()
{
    const QString env = qEnvironmentVariable("PENWRIGHT_THESAURUS");
    const QStringList candidates = {
        env,
        // The thesaurus that comes with the LibreOffice we run (the one Windows uses).
        LokEngine::programDir() + QStringLiteral("/../share/extensions/dict-en/th_en_US_v2.idx"),
        QStringLiteral("/usr/share/mythes/th_en_US_v2.idx"),        // Arch (mythes-en), Debian/Ubuntu
        QStringLiteral("/usr/share/myspell/dicts/th_en_US_v2.idx"), // older layouts
        QStringLiteral("/usr/lib/libreoffice/share/extensions/dict-en/th_en_US_v2.idx"),
        QStringLiteral("/opt/libreoffice/share/extensions/dict-en/th_en_US_v2.idx"),
        // The Mac LibreOffice keeps its share folder in Contents/Resources, beside Frameworks.
        LokEngine::programDir() + QStringLiteral("/../Resources/extensions/dict-en/th_en_US_v2.idx"),
    };
    for (const QString &c : candidates) {
        if (!c.isEmpty() && QFileInfo::exists(c))
            return c;
    }
    return {};
}

bool Thesaurus::open(const QString &idxPath)
{
    m_index.clear();
    const QString idx = idxPath.isEmpty() ? findDefault() : idxPath;
    if (idx.isEmpty())
        return false;
    QFile file(idx);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    file.readLine(); // encoding
    file.readLine(); // entry count
    while (!file.atEnd()) {
        const QByteArray line = file.readLine().trimmed();
        const int bar = line.lastIndexOf('|');
        if (bar > 0)
            m_index.insert(QString::fromUtf8(line.left(bar)), line.mid(bar + 1).toLongLong());
    }
    m_datPath = idx.left(idx.size() - 4) + QStringLiteral(".dat");
    if (!QFileInfo::exists(m_datPath))
        m_index.clear();
    return isOpen();
}

QVector<Thesaurus::Meaning> Thesaurus::lookup(const QString &word) const
{
    QVector<Meaning> result;
    const QString w = word.trimmed();
    auto it = m_index.constFind(w);
    if (it == m_index.constEnd())
        it = m_index.constFind(w.toLower());
    if (it == m_index.constEnd())
        return result;
    QFile file(m_datPath);
    if (!file.open(QIODevice::ReadOnly) || !file.seek(it.value()))
        return result;
    const QByteArray head = file.readLine().trimmed(); // "word|count"
    const int count = head.mid(head.lastIndexOf('|') + 1).toInt();
    static const QRegularExpression note(QStringLiteral("\\s*\\((generic|similar|related|antonym)[^)]*\\)"));
    for (int i = 0; i < count && !file.atEnd(); ++i) {
        const QStringList parts = QString::fromUtf8(file.readLine().trimmed()).split(QLatin1Char('|'));
        if (parts.isEmpty())
            continue;
        Meaning m;
        m.partOfSpeech = parts.first();
        m.partOfSpeech.remove(QLatin1Char('(')).remove(QLatin1Char(')'));
        for (int j = 1; j < parts.size(); ++j) {
            QString syn = parts[j];
            if (syn.contains(QStringLiteral("(antonym)")))
                continue;
            syn.remove(note);
            syn = syn.trimmed();
            if (!syn.isEmpty() && !m.synonyms.contains(syn) && syn.compare(w, Qt::CaseInsensitive) != 0)
                m.synonyms << syn;
        }
        if (!m.synonyms.isEmpty())
            result << m;
    }
    return result;
}
