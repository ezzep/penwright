// SPDX-License-Identifier: GPL-3.0-or-later
#include "profileconfig.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>

namespace ProfileConfig
{
namespace
{
QString registryPath(const QString &profileDir)
{
    return profileDir + QStringLiteral("/user/registrymodifications.xcu");
}
}

QString read(const QString &profileDir)
{
    QFile in(registryPath(profileDir));
    return in.open(QIODevice::ReadOnly) ? QString::fromUtf8(in.readAll()) : QString();
}

QString propItem(const QString &path, const QString &name, const QString &value)
{
    return QStringLiteral("<item oor:path=\"%1\"><prop oor:name=\"%2\" oor:op=\"fuse\"><value>%3</value></prop></item>")
        .arg(path, name, value.toHtmlEscaped());
}

bool merge(const QString &profileDir, const QStringList &items, QString *error)
{
    QDir().mkpath(profileDir + QStringLiteral("/user"));
    QString xml = read(profileDir);
    if (!xml.contains(QStringLiteral("</oor:items>"))) {
        xml = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                             "<oor:items xmlns:oor=\"http://openoffice.org/2001/registry\" "
                             "xmlns:xs=\"http://www.w3.org/2001/XMLSchema\" "
                             "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">\n</oor:items>\n");
    }
    static const QRegularExpression keyRe(QStringLiteral("^<item oor:path=\"([^\"]*)\"><(?:prop|node) oor:name=\"([^\"]*)\""));
    QStringList keys;
    for (const QString &item : items) {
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

    const QString path = registryPath(profileDir);
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(merged.toUtf8()) < 0 || !out.commit()) {
        if (error)
            *error = QStringLiteral("Could not write %1").arg(path);
        return false;
    }
    return true;
}
}
