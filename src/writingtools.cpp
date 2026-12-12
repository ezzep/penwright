// SPDX-License-Identifier: GPL-3.0-or-later
#include "writingtools.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QTextStream>
#include <QUrl>

namespace WritingTools
{
namespace
{
const QString kBiblicalDic = QStringLiteral("penwright-biblical.dic");
const QString kPersonalDic = QStringLiteral("penwright-personal.dic");

QString xmlEscape(const QString &text)
{
    return text.toHtmlEscaped();
}

QString propItem(const QString &path, const QString &name, const QString &value)
{
    return QStringLiteral("<item oor:path=\"%1\"><prop oor:name=\"%2\" oor:op=\"fuse\"><value>%3</value></prop></item>")
        .arg(path, name, xmlEscape(value));
}

QString listValue(const QStringList &values)
{
    QString out;
    for (const QString &v : values)
        out += QStringLiteral("<it>%1</it>").arg(xmlEscape(v));
    return out;
}

/// Writes a LibreOffice user dictionary. Rewrites the file only when the words change,
/// so LibreOffice's own additions to the personal dictionary are never lost.
bool writeUserDictionary(const QString &path, const QStringList &words)
{
    QString text = QStringLiteral("OOoUserDict1\nlang: <none>\ntype: positive\n---\n");
    for (const QString &w : words)
        text += w + QLatin1Char('\n');
    QFile existing(path);
    if (existing.open(QIODevice::ReadOnly) && QString::fromUtf8(existing.readAll()) == text)
        return true;
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly))
        return false;
    out.write(text.toUtf8());
    return out.commit();
}

QStringList readUserDictionary(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
    const int start = lines.indexOf(QStringLiteral("---"));
    QStringList words;
    for (int i = start + 1; i < lines.size(); ++i) {
        if (!lines[i].trimmed().isEmpty())
            words << lines[i].trimmed();
    }
    return words;
}
}

QString dataDir()
{
    QStringList candidates;
    const QString env = qEnvironmentVariable("PENWRIGHT_DATA_DIR");
    if (!env.isEmpty())
        candidates << env;
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty())
        candidates << appDir + QStringLiteral("/../share/penwright");
    candidates << QStringLiteral(PENWRIGHT_INSTALL_DATA_DIR) << QStringLiteral("/usr/share/penwright")
               << QStringLiteral(PENWRIGHT_SOURCE_DATA_DIR); // running from the build tree
    for (const QString &dir : candidates) {
        if (QFileInfo::exists(dir + QStringLiteral("/wordlists")) || QFileInfo::exists(dir + QStringLiteral("/hunspell")))
            return QDir(dir).canonicalPath();
    }
    return {};
}

QString bundledDictionary()
{
    const QString dir = dataDir();
    const QString aff = dir + QStringLiteral("/hunspell/en_US-large.aff");
    return !dir.isEmpty() && QFileInfo::exists(aff) ? aff : QString();
}

QString biblicalWordList()
{
    const QString dir = dataDir();
    const QString list = dir + QStringLiteral("/wordlists/biblical-en.txt");
    return !dir.isEmpty() && QFileInfo::exists(list) ? list : QString();
}

QStringList readWordList(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    QStringList words;
    QTextStream in(&file);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (!line.isEmpty() && !line.startsWith(QLatin1Char('#')))
            words << line;
    }
    return words;
}

QString personalDictionaryPath(const QString &profileDir)
{
    return profileDir + QStringLiteral("/user/wordbook/") + kPersonalDic;
}

bool addToPersonalDictionary(const QString &profileDir, const QString &word)
{
    const QString w = word.trimmed();
    if (w.isEmpty() || w.contains(QLatin1Char('\n')))
        return false;
    const QString path = personalDictionaryPath(profileDir);
    QDir().mkpath(QFileInfo(path).path());
    QStringList words = readUserDictionary(path);
    if (words.contains(w))
        return true;
    words << w;
    words.sort(Qt::CaseInsensitive);
    return writeUserDictionary(path, words);
}

bool prepareProfile(const QString &profileDir, const Settings &settings, QString *error)
{
    const QString userDir = profileDir + QStringLiteral("/user");
    const QString wordbook = userDir + QStringLiteral("/wordbook");
    QDir().mkpath(wordbook);

    // User dictionaries: LibreOffice loads every .dic in the wordbook folder.
    const QString biblical = biblicalWordList();
    if (!biblical.isEmpty())
        writeUserDictionary(wordbook + QLatin1Char('/') + kBiblicalDic, readWordList(biblical));
    const QString personal = personalDictionaryPath(profileDir);
    if (!QFileInfo::exists(personal))
        writeUserDictionary(personal, {});

    // Settings we own, as registrymodifications.xcu items.
    const QString lingu = QStringLiteral("/org.openoffice.Office.Linguistic");
    const QString ltPath = lingu + QStringLiteral("/GrammarChecking/LanguageTool");
    QString url = settings.languageToolUrl.trimmed();
    while (url.endsWith(QLatin1Char('/')))
        url.chop(1);
    if (!url.endsWith(QStringLiteral("/v2")))
        url += QStringLiteral("/v2");

    QStringList items;
    items << propItem(ltPath, QStringLiteral("BaseURL"), url);
    items << propItem(ltPath, QStringLiteral("IsEnabled"), settings.grammar ? QStringLiteral("true") : QStringLiteral("false"));
    items << QStringLiteral("<item oor:path=\"%1/ServiceManager/GrammarCheckerList\"><prop oor:name=\"en-US\" oor:op=\"fuse\" "
                            "oor:type=\"oor:string-list\"><value>%2</value></prop></item>")
                 .arg(lingu, settings.grammar ? listValue({QStringLiteral("org.openoffice.lingu.LanguageToolGrammarChecker")}) : QString());

    const QString aff = bundledDictionary();
    if (!aff.isEmpty()) {
        const QString dic = aff.left(aff.size() - 4) + QStringLiteral(".dic");
        items << QStringLiteral("<item oor:path=\"%1/ServiceManager/Dictionaries\"><node oor:name=\"Penwright_en_US_large\" oor:op=\"replace\">"
                                "<prop oor:name=\"Format\" oor:op=\"fuse\"><value>DICT_SPELL</value></prop>"
                                "<prop oor:name=\"Locales\" oor:op=\"fuse\"><value><it>en-US</it></value></prop>"
                                "<prop oor:name=\"Locations\" oor:op=\"fuse\"><value>%2</value></prop></node></item>")
                     .arg(lingu, listValue({QString::fromUtf8(QUrl::fromLocalFile(aff).toEncoded()),
                                            QString::fromUtf8(QUrl::fromLocalFile(dic).toEncoded())}));
    }

    const QString regPath = userDir + QStringLiteral("/registrymodifications.xcu");
    QString xml;
    QFile in(regPath);
    if (in.open(QIODevice::ReadOnly))
        xml = QString::fromUtf8(in.readAll());
    in.close();

    // User dictionaries are only consulted when listed as active. Keep whatever the list
    // already holds (LibreOffice's defaults, or the user's choices) and add ours.
    const QString dicListPath = lingu + QStringLiteral("/General/DictionaryList");
    QStringList active = {QStringLiteral("IgnoreAllList"), QStringLiteral("standard.dic"), QStringLiteral("en-US.dic"),
                          QStringLiteral("en-GB.dic"), QStringLiteral("technical.dic")};
    static const QRegularExpression activeRe(
        QStringLiteral("<item oor:path=\"[^\"]*/General/DictionaryList\"><prop oor:name=\"ActiveDictionaries\"[^>]*><value>(.*?)</value>"));
    if (const auto m = activeRe.match(xml); m.hasMatch()) {
        active.clear();
        static const QRegularExpression itRe(QStringLiteral("<it>([^<]*)</it>"));
        for (auto it = itRe.globalMatch(m.captured(1)); it.hasNext();)
            active << it.next().captured(1);
    }
    for (const QString &dic : {kBiblicalDic, kPersonalDic}) {
        if (!active.contains(dic))
            active << dic;
    }
    items << QStringLiteral("<item oor:path=\"%1\"><prop oor:name=\"ActiveDictionaries\" oor:op=\"fuse\"><value>%2</value></prop></item>")
                 .arg(dicListPath, listValue(active));

    // Merge: drop any earlier copy of each item, keep everything else LibreOffice wrote.
    if (!xml.contains(QStringLiteral("</oor:items>"))) {
        xml = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                             "<oor:items xmlns:oor=\"http://openoffice.org/2001/registry\" "
                             "xmlns:xs=\"http://www.w3.org/2001/XMLSchema\" "
                             "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">\n</oor:items>\n");
    }
    static const QRegularExpression keyRe(QStringLiteral("^<item oor:path=\"([^\"]*)\"><(?:prop|node) oor:name=\"([^\"]*)\""));
    QStringList keys;
    for (const QString &item : std::as_const(items)) {
        const auto m = keyRe.match(item);
        keys << m.captured(1) + QLatin1Char('|') + m.captured(2);
    }
    static const QRegularExpression itemRe(QStringLiteral("<item oor:path=\"([^\"]*)\"><(?:prop|node) oor:name=\"([^\"]*)\".*?</item>\\n?"),
                                           QRegularExpression::DotMatchesEverythingOption);
    QString merged;
    qsizetype last = 0;
    for (auto it = itemRe.globalMatch(xml); it.hasNext();) {
        const auto m = it.next();
        merged += xml.mid(last, m.capturedStart() - last);
        if (!keys.contains(m.captured(1) + QLatin1Char('|') + m.captured(2)))
            merged += m.captured(0);
        last = m.capturedEnd();
    }
    merged += xml.mid(last);
    merged.replace(QStringLiteral("</oor:items>"), items.join(QLatin1Char('\n')) + QStringLiteral("\n</oor:items>"));

    QSaveFile out(regPath);
    if (!out.open(QIODevice::WriteOnly) || out.write(merged.toUtf8()) < 0 || !out.commit()) {
        if (error)
            *error = QStringLiteral("Could not write %1").arg(regPath);
        return false;
    }
    return true;
}

Settings loadSettings()
{
    QSettings s;
    Settings out;
    out.grammar = s.value(QStringLiteral("WritingTools/grammar"), out.grammar).toBool();
    out.languageToolUrl = s.value(QStringLiteral("WritingTools/languageToolUrl"), out.languageToolUrl).toString();
    // PENWRIGHT_GRAMMAR=0 or 1 overrides the saved choice (handy for troubleshooting).
    const QByteArray env = qgetenv("PENWRIGHT_GRAMMAR");
    if (!env.isEmpty())
        out.grammar = env != "0";
    return out;
}

void saveSettings(const Settings &settings)
{
    QSettings s;
    s.setValue(QStringLiteral("WritingTools/grammar"), settings.grammar);
    s.setValue(QStringLiteral("WritingTools/languageToolUrl"), settings.languageToolUrl);
}
}
