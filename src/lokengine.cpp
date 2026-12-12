// SPDX-License-Identifier: GPL-3.0-or-later
#include "lokengine.h"

#include <LibreOfficeKit/LibreOfficeKitInit.h>

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUrl>

LokEngine &LokEngine::instance()
{
    static LokEngine engine;
    return engine;
}

QString LokEngine::programDir()
{
    const QString env = qEnvironmentVariable("PENWRIGHT_LO_PATH");
    if (!env.isEmpty())
        return env;

    const QStringList candidates = {
        QStringLiteral(PENWRIGHT_LO_PROGRAM_DIR),
        QStringLiteral("/usr/lib/libreoffice/program"),
        QStringLiteral("/usr/lib64/libreoffice/program"),
        QStringLiteral("/opt/libreoffice/program"),
    };
    for (const QString &dir : candidates) {
        if (QFileInfo::exists(dir + QStringLiteral("/libmergedlo.so"))
            || QFileInfo::exists(dir + QStringLiteral("/libsofficeapp.so")))
            return dir;
    }
    return candidates.first();
}

bool LokEngine::start(QString *error)
{
    if (m_office)
        return true;

    // A private LibreOffice profile, so we never fight a running LibreOffice over its lock file.
    const QString profileDir =
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/lo-profile");
    QDir().mkpath(profileDir);
    const QByteArray profileUrl = QUrl::fromLocalFile(profileDir).toEncoded();

    const QByteArray dir = QFile::encodeName(programDir());
    lok::Office *office = lok::lok_cpp_init(dir.constData(), profileUrl.constData());
    if (!office) {
        m_lastError = QStringLiteral("Could not start the LibreOffice engine from %1. "
                                     "Is LibreOffice installed? Set PENWRIGHT_LO_PATH to its program folder.")
                          .arg(programDir());
        if (error)
            *error = m_lastError;
        return false;
    }
    m_office.reset(office);
    return true;
}

QString LokEngine::version() const
{
    if (!m_office)
        return {};
    char *info = m_office->getVersionInfo();
    if (!info)
        return {};
    const QJsonObject obj = QJsonDocument::fromJson(QByteArray(info)).object();
    free(info);
    return obj.value(QStringLiteral("ProductVersion")).toString() + obj.value(QStringLiteral("ProductExtension")).toString();
}

void LokEngine::shutdown()
{
    m_office.reset();
}
