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
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#include <cstdio>
#include <cstdlib>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

#ifdef Q_OS_WIN
// Windows keeps settings in the registry under the organization's name, and QSettings
// can't save anything without one. (Linux keeps its existing settings file name.)
static void setWindowsSettingsName()
{
    if (QCoreApplication::organizationName().isEmpty())
        QCoreApplication::setOrganizationName(QStringLiteral("Penwright"));
}
Q_COREAPP_STARTUP_FUNCTION(setWindowsSettingsName)
#endif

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

#ifdef Q_OS_WIN
    // The Windows installer puts LibreOffice next to Penwright (<app>/libreoffice/program);
    // otherwise use an installed LibreOffice.
    const QString appDir = QCoreApplication::applicationDirPath();
    QStringList candidates = {
        appDir + QStringLiteral("/libreoffice/program"),
        appDir + QStringLiteral("/../libreoffice/program"),
    };
    for (const char *key : {"HKEY_LOCAL_MACHINE\\SOFTWARE\\LibreOffice\\UNO\\InstallPath",
                            "HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\LibreOffice\\UNO\\InstallPath"}) {
        const QString dir = QSettings(QLatin1String(key), QSettings::NativeFormat).value(QStringLiteral("Default")).toString();
        if (!dir.isEmpty())
            candidates << QDir::fromNativeSeparators(dir);
    }
    for (const QString &base : {qEnvironmentVariable("ProgramFiles"), qEnvironmentVariable("ProgramW6432")})
        if (!base.isEmpty())
            candidates << QDir::fromNativeSeparators(base) + QStringLiteral("/LibreOffice/program");
    for (const QString &dir : std::as_const(candidates)) {
        if (QFileInfo::exists(dir + QStringLiteral("/mergedlo.dll")) || QFileInfo::exists(dir + QStringLiteral("/sofficeapp.dll")))
            return QDir::cleanPath(dir);
    }
    return QDir::cleanPath(candidates.first());
#elif defined(Q_OS_MACOS)
    // The Mac app carries its own LibreOffice inside Penwright.app/Contents/Resources;
    // its libraries live in LibreOffice.app/Contents/Frameworks.
    const QString appDir = QCoreApplication::applicationDirPath(); // Penwright.app/Contents/MacOS
    const QStringList candidates = {
        appDir + QStringLiteral("/../Resources/LibreOffice.app/Contents/Frameworks"),
        QStringLiteral(PENWRIGHT_LO_PROGRAM_DIR),
        QStringLiteral("/Applications/LibreOffice.app/Contents/Frameworks"),
    };
    for (const QString &dir : candidates) {
        if (QFileInfo::exists(dir + QStringLiteral("/libmergedlo.dylib")) || QFileInfo::exists(dir + QStringLiteral("/libsofficeapp.dylib")))
            return QDir::cleanPath(dir);
    }
    return QStringLiteral(PENWRIGHT_LO_PROGRAM_DIR);
#else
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
#endif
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
    // Penwright is updated as a whole; LibreOffice's own update check mustn't run inside it.
    appearance << ProfileConfig::propItem(
        QStringLiteral("/org.openoffice.Office.Jobs/Jobs/org.openoffice.Office.Jobs:Job['UpdateCheck']/Arguments"),
        QStringLiteral("AutoCheckEnabled"), QStringLiteral("false"));
    if (!ProfileConfig::merge(profile, appearance, &prepError))
        qWarning("%s", qPrintable(prepError));

    // lok_init wants native separators: on Windows it appends "\\..\\URE\\bin" etc. to it.
    const QByteArray dir = QFile::encodeName(QDir::toNativeSeparators(programDir()));
    const bool trace = qEnvironmentVariableIsSet("PENWRIGHT_TRACE");
    if (trace) {
        std::fprintf(stderr, "penwright: starting LibreOffice from %s, profile %s\n", dir.constData(), profileUrl.constData());
        std::fflush(stderr);
    }
    lok::Office *office = lok::lok_cpp_init(dir.constData(), profileUrl.constData());
    if (trace) {
        std::fprintf(stderr, "penwright: lok_init returned %p\n", static_cast<void *>(office));
        std::fflush(stderr);
    }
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
    // Comments: Penwright draws its own margin (ReviewMargin), so the engine mustn't paint them.
    office->setOptionalFeatures(LOK_FEATURE_PART_IN_INVALIDATION_CALLBACK | LOK_FEATURE_NO_TILED_ANNOTATIONS);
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

void LokEngine::exitNow(int code)
{
    std::fflush(nullptr);
#ifdef Q_OS_WIN
    TerminateProcess(GetCurrentProcess(), UINT(code));
#endif
    std::_Exit(code);
}

void LokEngine::shutdown()
{
    const bool trace = qEnvironmentVariableIsSet("PENWRIGHT_TRACE");
    if (trace) {
        std::fprintf(stderr, "penwright: stopping LibreOffice\n");
        std::fflush(stderr);
    }
    m_office.reset();
    if (trace) {
        std::fprintf(stderr, "penwright: LibreOffice stopped\n");
        std::fflush(stderr);
    }
}
