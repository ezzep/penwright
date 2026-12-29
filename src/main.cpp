// SPDX-License-Identifier: GPL-3.0-or-later
#include "convertcli.h"
#include "i18n.h"
#include "lokengine.h"
#include "languagetoolserver.h"
#include "mainwindow.h"
#ifdef HAVE_WEBENGINE
#include "claudepanel.h"
#endif
#include "theme.h"
#include "writingtools.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QFileOpenEvent>
#include <QIcon>
#include <QResource>
#include <QMessageBox>
#include <cstdio>
#include <cstdlib>

#ifdef HAVE_KF6
#include <KAboutData>
#endif

#ifdef Q_OS_MACOS
namespace
{
// The Finder doesn't pass documents on the command line: a double-clicked or dropped file
// arrives as a "file open" event instead.
class FileOpenHandler : public QObject
{
public:
    using QObject::QObject;
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::FileOpen) {
            const QString file = static_cast<QFileOpenEvent *>(event)->file();
            if (!file.isEmpty()) {
                auto *window = new MainWindow;
                if (window->load(file))
                    window->show();
                else
                    delete window;
            }
            return true;
        }
        return QObject::eventFilter(watched, event);
    }
};
}
#endif

#ifdef Q_OS_WIN
#include <windows.h>
#include <QDir>

// penwright.exe is a window program, so typed in a Command Prompt its output would vanish.
// For --convert, write to the console it was started from (when output isn't redirected).
static void attachParentConsole()
{
    if (GetStdHandle(STD_OUTPUT_HANDLE) || !AttachConsole(ATTACH_PARENT_PROCESS))
        return;
    std::freopen("CONOUT$", "w", stdout);
    std::freopen("CONOUT$", "w", stderr);
}
#endif

int main(int argc, char **argv)
{
    // "penwright --convert ...": convert files without a window (works without a display too).
    if (ConvertCli::wanted(argc, argv)) {
#ifdef Q_OS_WIN
        attachParentConsole();
#endif
        QCoreApplication app(argc, argv);
        app.setApplicationName(QStringLiteral("penwright"));
        app.setApplicationVersion(QStringLiteral(PENWRIGHT_VERSION));
        const int rc = ConvertCli::run(app.arguments());
        fflush(nullptr);
        LokEngine::exitNow(rc);
    }

#ifdef HAVE_WEBENGINE
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts); // the web engine asks for this
#endif
    QApplication app(argc, argv);
#ifdef Q_OS_MACOS
    // The Mac app carries the Breeze icons in Penwright.app/Contents/Resources/icons.
    QIcon::setThemeSearchPaths(QIcon::themeSearchPaths()
                               << QCoreApplication::applicationDirPath() + QStringLiteral("/../Resources/icons"));
#endif
#ifdef Q_OS_WIN
    // Windows has no icon themes of its own: the installer brings Breeze in share\icons,
    // as folders or as compiled resources (mounted where Qt looks, under :/icons).
    {
        const QString icons = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../share/icons"));
        for (const QString &theme : {QStringLiteral("breeze"), QStringLiteral("breeze-dark")}) {
            const QString rcc = icons + (theme == QLatin1String("breeze") ? QStringLiteral("/breeze-icons.rcc")
                                                                           : QStringLiteral("/breeze-icons-dark.rcc"));
            if (QFileInfo::exists(rcc))
                QResource::registerResource(rcc, QStringLiteral("/icons/") + theme);
        }
        QIcon::setThemeSearchPaths(QIcon::themeSearchPaths() << QStringLiteral(":/icons") << icons);
    }
#endif
    // Outside Plasma there may be no icon theme set; prefer Breeze when it's installed.
    bool haveBreeze = false;
    for (const QString &dir : QIcon::themeSearchPaths())
        haveBreeze = haveBreeze || QFileInfo::exists(dir + QStringLiteral("/breeze/index.theme"));
    if (haveBreeze) {
        if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor"))
            QIcon::setThemeName(QStringLiteral("breeze"));
        else
            QIcon::setFallbackThemeName(QStringLiteral("breeze")); // fills gaps in other themes
    }
    if (qEnvironmentVariableIsSet("PENWRIGHT_DEBUG_ICONS"))
        qDebug() << "icon theme" << QIcon::themeName() << QIcon::themeSearchPaths() << haveBreeze;
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("penwright"), QIcon(QStringLiteral(":/icons/penwright.svg"))));

#ifdef HAVE_KF6
    KLocalizedString::setApplicationDomain("penwright");
    KAboutData about(QStringLiteral("penwright"), i18n("Penwright"), QStringLiteral(PENWRIGHT_VERSION),
                     i18n("A word processor with a classic layout, built on the LibreOffice engine"),
                     KAboutLicense::GPL_V3);
    about.setDesktopFileName(QStringLiteral("penwright"));
    KAboutData::setApplicationData(about);
#else
    app.setApplicationName(QStringLiteral("penwright"));
    app.setApplicationDisplayName(QStringLiteral("Penwright"));
    app.setApplicationVersion(QStringLiteral(PENWRIGHT_VERSION));
    app.setDesktopFileName(QStringLiteral("penwright"));
#endif

    QCommandLineParser parser;
    parser.setApplicationDescription(i18n("Penwright word processor"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({QStringLiteral("convert"),
                      i18n("Convert old documents (.lwp) to a modern format without opening a window. "
                           "See penwright --convert --help.")});
    QCommandLineOption convertDialog(QStringLiteral("convert-dialog"),
                                     i18n("Open the Convert Word Pro Files window with the given files and folders."));
    parser.addOption(convertDialog);
    parser.addPositionalArgument(QStringLiteral("files"), i18n("Documents to open (.odt, .docx, .lwp, ...)"),
                                 QStringLiteral("[files...]"));
#ifdef HAVE_KF6
    about.setupCommandLine(&parser);
    parser.process(app);
    about.processCommandLine(&parser);
#else
    parser.process(app);
#endif

    // Start LanguageTool early: it takes a few seconds to load, and LibreOffice asks it
    // about each paragraph as soon as a document is open.
    const WritingTools::Settings writing = WritingTools::loadSettings();
    LanguageToolServer::instance().ensureRunning(writing.grammar, QUrl(writing.languageToolUrl));

    // The look comes first so the engine can start with matching page colors.
    Theme::instance().apply(Theme::saved());
    LokEngine::instance().setDarkPages(Theme::instance().darkPage());

    QString error;
    if (!LokEngine::instance().start(&error)) {
        QMessageBox::critical(nullptr, i18n("Penwright"), error);
        return 1;
    }

    QStringList files = parser.positionalArguments();
    if (parser.isSet(convertDialog)) {
        MainWindow::showConvertDialog(files);
        files.clear();
    } else if (files.isEmpty())
        files << QString();
    int opened = 0;
    for (const QString &file : std::as_const(files)) {
        auto *window = new MainWindow;
        if (window->load(file)) {
            window->show();
            ++opened;
        } else {
            delete window;
        }
    }
    if (!opened && !parser.isSet(convertDialog)) {
        auto *window = new MainWindow;
        if (!window->load(QString()))
            return 1;
        window->show();
    }

#ifdef Q_OS_MACOS
    app.installEventFilter(new FileOpenHandler(&app));
#endif
    const int rc = app.exec();
    // Close documents, stop LibreOffice, then leave without running LibreOffice's
    // static destructors, which crash once the engine is down.
    QApplication::closeAllWindows();
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
#ifdef HAVE_WEBENGINE
    ClaudePanel::shutdown();
#endif
    LokEngine::instance().shutdown();
    LanguageToolServer::instance().stop();
    fflush(nullptr);
    LokEngine::exitNow(rc);
}
