// SPDX-License-Identifier: GPL-3.0-or-later
#include "convertcli.h"
#include "i18n.h"
#include "lokengine.h"
#include "languagetoolserver.h"
#include "mainwindow.h"
#include "theme.h"
#include "writingtools.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QFileOpenEvent>
#include <QIcon>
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

int main(int argc, char **argv)
{
    // "penwright --convert ...": convert files without a window (works without a display too).
    if (ConvertCli::wanted(argc, argv)) {
        QCoreApplication app(argc, argv);
        app.setApplicationName(QStringLiteral("penwright"));
        app.setApplicationVersion(QStringLiteral(PENWRIGHT_VERSION));
        const int rc = ConvertCli::run(app.arguments());
        fflush(nullptr);
        std::_Exit(rc);
    }

    QApplication app(argc, argv);
#ifdef Q_OS_MACOS
    // The Mac app carries the Breeze icons in Penwright.app/Contents/Resources/icons.
    QIcon::setThemeSearchPaths(QIcon::themeSearchPaths()
                               << QCoreApplication::applicationDirPath() + QStringLiteral("/../Resources/icons"));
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
    LokEngine::instance().shutdown();
    LanguageToolServer::instance().stop();
    fflush(nullptr);
    std::_Exit(rc);
}
