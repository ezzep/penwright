// SPDX-License-Identifier: GPL-3.0-or-later
#include "batchconvert.h"
#include "lokengine.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QUrl>

#include <algorithm>
#include <memory>

namespace BatchConvert
{
QStringList formats()
{
    return {QStringLiteral("odt"), QStringLiteral("docx"), QStringLiteral("pdf"), QStringLiteral("rtf")};
}

QStringList folderSuffixes()
{
    // .mwp is a Word Pro SmartMaster (template); LibreOffice reads it with the same filter.
    return {QStringLiteral("lwp"), QStringLiteral("mwp")};
}

bool looksLikeWordPro(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QByteArray head = f.read(20);
    // Word Pro 96 to Millennium files begin with "WordPro"; the object stream marker "LWP7"
    // follows at byte 16.
    return head.startsWith("WordPro") || head.mid(16, 4) == "LWP7";
}

namespace
{
bool isPickedUp(const QFileInfo &info)
{
    return folderSuffixes().contains(info.suffix().toLower());
}

QString targetIn(const QString &dir, const QFileInfo &source, const QString &format)
{
    return QDir(dir).filePath(source.completeBaseName() + QLatin1Char('.') + format);
}

/// "name.odt" -> "name (2).odt" until it is free in @p taken.
QString unclaimed(const QString &target, const QSet<QString> &taken)
{
    if (!taken.contains(target))
        return target;
    const QFileInfo info(target);
    for (int n = 2;; ++n) {
        const QString candidate = info.dir().filePath(QStringLiteral("%1 (%2).%3").arg(info.completeBaseName()).arg(n).arg(info.suffix()));
        if (!taken.contains(candidate))
            return candidate;
    }
}
}

Plan plan(const QStringList &inputs, const Options &options)
{
    Plan result;
    QSet<QString> seenSources;
    QSet<QString> takenTargets;
    const QString format = options.format.toLower();

    auto add = [&](const QFileInfo &source, const QString &root) {
        const QString path = source.absoluteFilePath();
        if (seenSources.contains(path))
            return;
        seenSources.insert(path);
        QString dir = source.absolutePath();
        if (!options.outputDir.isEmpty()) {
            const QString relative = QDir(root).relativeFilePath(source.absolutePath());
            dir = QDir::cleanPath(QDir(options.outputDir).absoluteFilePath(relative));
        }
        const QString target = unclaimed(targetIn(dir, source, format), takenTargets);
        takenTargets.insert(target);
        result.jobs.append({path, target});
    };

    for (const QString &input : inputs) {
        const QFileInfo info(input);
        if (!info.exists()) {
            result.missing << input;
        } else if (info.isDir()) {
            QStringList found;
            QDirIterator it(info.absoluteFilePath(), QDir::Files | QDir::Readable,
                            options.recursive ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
            while (it.hasNext()) {
                const QString path = it.next();
                if (isPickedUp(QFileInfo(path)))
                    found << path;
            }
            // Folder order first, then name, so the list reads like a file manager.
            std::sort(found.begin(), found.end(), [](const QString &a, const QString &b) {
                const QFileInfo fa(a), fb(b);
                if (fa.absolutePath() != fb.absolutePath())
                    return QString::compare(fa.absolutePath(), fb.absolutePath(), Qt::CaseInsensitive) < 0;
                return QString::compare(fa.fileName(), fb.fileName(), Qt::CaseInsensitive) < 0;
            });
            for (const QString &path : std::as_const(found))
                add(QFileInfo(path), info.absoluteFilePath());
        } else {
            add(info, info.absolutePath());
        }
    }
    return result;
}

QString partialPath(const QString &target)
{
    const QFileInfo info(target);
    return info.dir().filePath(QLatin1Char('.') + info.fileName() + QStringLiteral(".penwright-partial"));
}

namespace
{
QString engineError()
{
    lok::Office *office = LokEngine::instance().office();
    char *msg = office->getError();
    QString text = msg ? QString::fromUtf8(msg).trimmed() : QString();
    if (msg)
        office->freeError(msg);
    return text;
}

void setMessage(QString *message, const QString &text)
{
    if (message)
        *message = text;
}
}

Result convert(const Job &job, const Options &options, QString *message)
{
    setMessage(message, QString());
    const QFileInfo source(job.source);
    if (!source.isFile() || !source.isReadable()) {
        setMessage(message, QStringLiteral("The file can't be read."));
        return Result::Failed;
    }
    if (QFileInfo::exists(job.target) && !options.overwrite) {
        setMessage(message, QStringLiteral("Already converted."));
        return Result::Skipped;
    }
    if (folderSuffixes().contains(source.suffix().toLower()) && !looksLikeWordPro(job.source)) {
        // LibreOffice would quietly open such a file as plain text and "succeed" with garbage.
        setMessage(message, QStringLiteral("This isn't a Word Pro document, or it is damaged."));
        return Result::Failed;
    }
    if (!LokEngine::instance().isStarted()) {
        setMessage(message, QStringLiteral("The LibreOffice engine isn't running."));
        return Result::Failed;
    }
    const QFileInfo target(job.target);
    if (!QDir().mkpath(target.absolutePath())) {
        setMessage(message, QStringLiteral("Could not create the folder %1.").arg(target.absolutePath()));
        return Result::Failed;
    }

    const QByteArray url = QUrl::fromLocalFile(source.absoluteFilePath()).toEncoded();
    std::unique_ptr<lok::Document> doc(LokEngine::instance().office()->documentLoad(url.constData(), "Language=en-US"));
    if (!doc) {
        const QString why = engineError();
        setMessage(message, why.isEmpty() || why.contains(QLatin1String("loadComponentFromURL"))
                                ? QStringLiteral("LibreOffice could not read this file. It may be damaged.")
                                : why);
        return Result::Failed;
    }

    const QString partial = partialPath(job.target);
    QFile::remove(partial);
    const QByteArray partialUrl = QUrl::fromLocalFile(partial).toEncoded();
    const QByteArray format = options.format.toLower().toUtf8();
    const bool saved = doc->saveAs(partialUrl.constData(), format.constData(), nullptr);
    doc.reset(); // closes the original and releases LibreOffice's lock on it
    if (!saved || !QFileInfo(partial).isFile() || QFileInfo(partial).size() == 0) {
        const QString why = engineError();
        QFile::remove(partial);
        setMessage(message, why.isEmpty() ? QStringLiteral("LibreOffice could not write the %1 file.").arg(options.format) : why);
        return Result::Failed;
    }

    if (options.keepDates) {
        QFile out(partial);
        if (out.open(QIODevice::ReadWrite))
            out.setFileTime(source.lastModified(), QFileDevice::FileModificationTime);
    }
    if (QFileInfo::exists(job.target) && !QFile::remove(job.target)) {
        QFile::remove(partial);
        setMessage(message, QStringLiteral("Could not replace the existing %1.").arg(target.fileName()));
        return Result::Failed;
    }
    if (!QFile::rename(partial, job.target)) {
        QFile::remove(partial);
        setMessage(message, QStringLiteral("Could not write %1.").arg(job.target));
        return Result::Failed;
    }
    return Result::Converted;
}

QString resultName(Result result)
{
    switch (result) {
    case Result::Converted:
        return QStringLiteral("converted");
    case Result::Skipped:
        return QStringLiteral("skipped");
    case Result::Failed:
        break;
    }
    return QStringLiteral("failed");
}

Result resultFromName(const QString &name)
{
    if (name == QLatin1String("converted"))
        return Result::Converted;
    if (name == QLatin1String("skipped"))
        return Result::Skipped;
    return Result::Failed;
}

QString csvLine(const QStringList &fields)
{
    QStringList quoted;
    for (QString field : fields) {
        if (field.contains(QLatin1Char(',')) || field.contains(QLatin1Char('"')) || field.contains(QLatin1Char('\n'))) {
            field.replace(QLatin1Char('"'), QStringLiteral("\"\""));
            field = QLatin1Char('"') + field + QLatin1Char('"');
        }
        quoted << field;
    }
    return quoted.join(QLatin1Char(','));
}
}
