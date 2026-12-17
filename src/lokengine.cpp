// SPDX-License-Identifier: GPL-3.0-or-later
#include "lokengine.h"
#include "profileconfig.h"

#include <LibreOfficeKit/LibreOfficeKitEnums.h>
#include <LibreOfficeKit/LibreOfficeKitInit.h>

#include <QCoreApplication>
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

    QStringList candidates;
#ifdef Q_OS_MACOS
    // The Mac app carries its own LibreOffice inside Penwright.app/Contents/Resources;
    // its libraries live in LibreOffice.app/Contents/Frameworks.
    const QString appDir = QCoreApplication::applicationDirPath(); // Penwright.app/Contents/MacOS
    if (!appDir.isEmpty())
        candidates << appDir + QStringLiteral("/../Resources/LibreOffice.app/Contents/Frameworks");
    candidates << QStringLiteral(PENWRIGHT_LO_PROGRAM_DIR)
               << QStringLiteral("/Applications/LibreOffice.app/Contents/Frameworks");
    const QString suffix = QStringLiteral(".dylib");
#else
    candidates << QStringLiteral(PENWRIGHT_LO_PROGRAM_DIR) << QStringLiteral("/usr/lib/libreoffice/program")
               << QStringLiteral("/usr/lib64/libreoffice/program") << QStringLiteral("/opt/libreoffice/program");
    const QString suffix = QStringLiteral(".so");
#endif
    for (const QString &dir : std::as_const(candidates)) {
        if (QFileInfo::exists(dir + QStringLiteral("/libmergedlo") + suffix)
            || QFileInfo::exists(dir + QStringLiteral("/libsofficeapp") + suffix))
            return QDir::cleanPath(dir);
    }
    return QStringLiteral(PENWRIGHT_LO_PROGRAM_DIR);
}

namespace
{
QString &profileOverride()
{
    static QString dir;
    return dir;
}
}

void LokEngine::setProfileDir(const QString &dir)
{
    profileOverride() = dir;
}

QString LokEngine::profileDir()
{
    if (!profileOverride().isEmpty())
        return profileOverride();
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/lo-profile");
}

QString LokEngine::colorSchemeName(bool dark)
{
    return dark ? QStringLiteral("PENWRIGHT_DARK") : QStringLiteral("COLOR_SCHEME_LIBREOFFICE_AUTOMATIC");
}

void LokEngine::setWritingSettings(const WritingTools::Settings &settings)
{
    m_writing = settings;
    m_writingSet = true;
}

bool LokEngine::start(QString *error)
{
    if (m_office)
        return true;

    // A private LibreOffice profile, so we never fight a running LibreOffice over its lock file.
    const QString profile = profileDir();
    QDir().mkpath(profile);
    const QByteArray profileUrl = QUrl::fromLocalFile(profile).toEncoded();

    // LibreOfficeKit switches spell checking off unless told which languages to load.
    if (!qEnvironmentVariableIsSet("LOK_ALLOWLIST_LANGUAGES"))
        qputenv("LOK_ALLOWLIST_LANGUAGES", "en_US");
    if (!m_writingSet)
        m_writing = WritingTools::loadSettings();
    QString prepError;
    if (!WritingTools::prepareProfile(profile, m_writing, &prepError))
        qWarning("%s", qPrintable(prepError));
    // Our dark page colors, as a LibreOffice color scheme, and the one to start with.
    const QString schemes = QStringLiteral("/org.openoffice.Office.UI/ColorScheme/ColorSchemes");
    const QString dark = colorSchemeName(true);
    QStringList appearance;
    appearance << QStringLiteral("<item oor:path=\"%1\"><node oor:name=\"%2\" oor:op=\"replace\"></node></item>").arg(schemes, dark);
    const std::pair<const char *, int> colors[] = {
        {"DocColor", 0x1E1F22}, {"FontColor", 0xDCDCDC}, {"DocBoundaries", 0x5A5D63}, {"AppBackground", 0x1A1B1D},
        {"Links", 0x6CA0F5},    {"LinksVisited", 0xB48EF0},
    };
    for (const auto &[group, color] : colors)
        appearance << ProfileConfig::propItem(QStringLiteral("%1/org.openoffice.Office.UI:ColorScheme['%2']/%3").arg(schemes, dark, QLatin1String(group)),
                                              QStringLiteral("Color"), QString::number(color));
    appearance << ProfileConfig::propItem(QStringLiteral("/org.openoffice.Office.UI/ColorScheme"), QStringLiteral("CurrentColorScheme"),
                                          colorSchemeName(m_darkPages));
    if (!ProfileConfig::merge(profile, appearance, &prepError))
        qWarning("%s", qPrintable(prepError));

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
    // Repaint requests must name the part (page area) they are for. Newer LibreOffice
    // (25.x and later) only passes on requests for areas we painted, keyed by part, and
    // without this it files them under "every part", which matches nothing we painted, so
    // the page would never update after an edit.
    office->setOptionalFeatures(LOK_FEATURE_PART_IN_INVALIDATION_CALLBACK);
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
