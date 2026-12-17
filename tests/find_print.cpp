// SPDX-License-Identifier: GPL-3.0-or-later
// Find & Replace through the bar in the real window, and printing through DocumentPrinter.
#include "documentprinter.h"
#include "documentview.h"
#include "findreplacebar.h"
#include "lokcommands.h"
#include "lokdocument.h"
#include "lokengine.h"
#include "mainwindow.h"

#include <poppler-qt6.h>

#include <QApplication>
#include <QFile>
#include <QLineEdit>
#include <QPrinter>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>
#include <cstdlib>

namespace
{
const QString Sample = QStringLiteral("The quick brown Fox jumps over the lazy dog. A fox is quick.");

QString selectedText(LokDocument *doc)
{
    return QString::fromUtf8(doc->selection("text/plain;charset=utf-8"));
}
}

class FindPrint : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        QString error;
        QVERIFY2(LokEngine::instance().start(&error), qPrintable(error));
        m_window = new MainWindow;
        QVERIFY(m_window->load(QString()));
        m_window->resize(1100, 800);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        m_view = m_window->findChild<DocumentView *>();
        m_bar = m_window->findChild<FindReplaceBar *>();
        QVERIFY(m_view && m_bar);
        QTest::qWait(1500);
        m_doc = m_view->document();
        QVERIFY(m_doc);
        QTest::mouseClick(m_view->viewport(), Qt::LeftButton, {}, m_view->viewport()->rect().center());
        QTest::qWait(300);
        QTest::keyClicks(QApplication::focusWidget() ? QApplication::focusWidget() : m_view, Sample);
        QVERIFY(QTest::qWaitFor([&] { return LokCommands::plainText(m_doc).contains(Sample); }, 20000));
        m_doc->uno(".uno:GoToStartOfDoc");
        QTest::qWait(300);
    }

    void findShowsTheBarAndSelectsMatches()
    {
        QVERIFY(!m_bar->isVisible());
        m_window->showFindReplace();
        QVERIFY(m_bar->isVisible());
        auto *find = m_bar->findChild<QLineEdit *>(QStringLiteral("findText"));
        QVERIFY(find);
        find->setText(QStringLiteral("fox"));
        m_bar->setOptions(false, false, false);

        m_bar->findNext();
        QVERIFY2(QTest::qWaitFor([&] { return selectedText(m_doc) == QLatin1String("Fox"); }, 10000),
                 qPrintable(selectedText(m_doc)));
        m_bar->findNext();
        QVERIFY2(QTest::qWaitFor([&] { return selectedText(m_doc) == QLatin1String("fox"); }, 10000),
                 qPrintable(selectedText(m_doc)));
        QVERIFY(m_bar->statusText().isEmpty());

        // Match case skips "Fox"; going on wraps around to the same "fox".
        m_bar->setOptions(true, false, false);
        m_bar->findPrevious();
        QTest::qWait(500);
        QCOMPARE(selectedText(m_doc), QStringLiteral("fox"));
        m_bar->setOptions(false, false, false);
    }

    void notFoundIsReported()
    {
        m_bar->findChild<QLineEdit *>(QStringLiteral("findText"))->setText(QStringLiteral("zebra"));
        m_bar->findNext();
        QVERIFY2(QTest::qWaitFor([&] { return !m_bar->statusText().isEmpty(); }, 10000), "no answer from the engine");
        QCOMPARE(m_bar->statusText(), QStringLiteral("Not found"));
    }

    void wholeWordsOnly()
    {
        m_bar->findChild<QLineEdit *>(QStringLiteral("findText"))->setText(QStringLiteral("quic"));
        m_bar->setOptions(false, true, false);
        m_bar->findNext();
        QVERIFY(QTest::qWaitFor([&] { return m_bar->statusText() == QLatin1String("Not found"); }, 10000));
        m_bar->setOptions(false, false, false);
    }

    void replaceAllCountsAndReplaces()
    {
        m_bar->findChild<QLineEdit *>(QStringLiteral("findText"))->setText(QStringLiteral("quick"));
        m_bar->findChild<QLineEdit *>(QStringLiteral("replaceText"))->setText(QStringLiteral("swift"));
        m_bar->replaceAll();
        QVERIFY2(QTest::qWaitFor([&] { return LokCommands::plainText(m_doc).count(QLatin1String("swift")) == 2; }, 15000),
                 qPrintable(LokCommands::plainText(m_doc)));
        QCOMPARE(m_bar->statusText(), QStringLiteral("Replaced 2 matches"));
        QVERIFY(!LokCommands::plainText(m_doc).contains(QLatin1String("quick")));
        // One Undo brings every match back, and Redo replaces them again.
        m_doc->uno(".uno:Undo");
        QVERIFY2(QTest::qWaitFor([&] { return LokCommands::plainText(m_doc).count(QLatin1String("quick")) == 2; }, 10000),
                 qPrintable(LokCommands::plainText(m_doc)));
        m_doc->uno(".uno:Redo");
        QVERIFY(QTest::qWaitFor([&] { return LokCommands::plainText(m_doc).count(QLatin1String("swift")) == 2; }, 10000));
    }

    void replaceOne()
    {
        m_doc->uno(".uno:GoToStartOfDoc");
        QTest::qWait(300);
        m_bar->findChild<QLineEdit *>(QStringLiteral("findText"))->setText(QStringLiteral("lazy"));
        m_bar->findChild<QLineEdit *>(QStringLiteral("replaceText"))->setText(QStringLiteral("sleepy"));
        m_bar->findNext();
        QVERIFY(QTest::qWaitFor([&] { return selectedText(m_doc) == QLatin1String("lazy"); }, 10000));
        m_bar->replace();
        QVERIFY2(QTest::qWaitFor([&] { return LokCommands::plainText(m_doc).contains(QLatin1String("sleepy dog")); }, 10000),
                 qPrintable(LokCommands::plainText(m_doc)));
    }

    void regularExpressions()
    {
        m_bar->findChild<QLineEdit *>(QStringLiteral("findText"))->setText(QStringLiteral("d[aeiou]g"));
        m_bar->findChild<QLineEdit *>(QStringLiteral("replaceText"))->setText(QStringLiteral("cat"));
        m_bar->setOptions(false, false, true);
        m_bar->replaceAll();
        QVERIFY2(QTest::qWaitFor([&] { return LokCommands::plainText(m_doc).contains(QLatin1String("sleepy cat")); }, 10000),
                 qPrintable(LokCommands::plainText(m_doc)));
        QCOMPARE(m_bar->statusText(), QStringLiteral("Replaced 1 match"));
        m_bar->setOptions(false, false, false);
    }

    void escapeClosesTheBar()
    {
        m_bar->findChild<QLineEdit *>(QStringLiteral("findText"))->setFocus();
        QTest::keyClick(m_bar->findChild<QLineEdit *>(QStringLiteral("findText")), Qt::Key_Escape);
        QVERIFY(QTest::qWaitFor([&] { return !m_bar->isVisible(); }, 2000));
    }

    void printsTheDocumentText()
    {
        // Two pages, so the page range can be checked.
        m_doc->uno(".uno:GoToEndOfDoc");
        m_doc->uno(".uno:InsertPagebreak");
        QTest::keyClicks(m_view, QStringLiteral("Second page"));
        QVERIFY(QTest::qWaitFor([&] { return LokCommands::plainText(m_doc).contains(QLatin1String("Second page")); }, 15000));
        // A dark page on screen must still print black on white.
        m_doc->setDarkPage(true);
        QTest::qWait(500);

        DocumentPrinter pages;
        QString error;
        QVERIFY2(pages.prepare(m_doc, &error), qPrintable(error));
        QCOMPARE(pages.pageCount(), 2);
        const QSizeF size = pages.pageSize(0);
        QVERIFY2(size.width() > 500 && size.height() > 700, qPrintable(QStringLiteral("%1 x %2").arg(size.width()).arg(size.height())));

        QTemporaryDir dir;
        // What the engine itself exports, to compare the printout with.
        QVERIFY(m_doc->saveAs(dir.filePath(QStringLiteral("engine.pdf")), QStringLiteral("pdf"), false));
        auto engine = Poppler::Document::load(dir.filePath(QStringLiteral("engine.pdf")));
        QVERIFY(engine);
        QVERIFY(engine->page(0)->text(QRectF()).contains(QLatin1String("swift brown Fox")));
        QPrinter printer(QPrinter::HighResolution);
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(dir.filePath(QStringLiteral("out.pdf")));
        pages.setUpPrinter(&printer);
        QVERIFY(pages.print(&printer, 1));

        auto out = Poppler::Document::load(printer.outputFileName());
        QVERIFY(out);
        QCOMPARE(out->numPages(), 2);
        // Text is drawn as outlines, so compare pictures: the printout must look like the export.
        for (int i = 0; i < 2; ++i) {
            const QImage want = engine->page(i)->renderToImage(150, 150).convertToFormat(QImage::Format_Grayscale8);
            const QImage got = out->page(i)->renderToImage(150, 150).convertToFormat(QImage::Format_Grayscale8);
            if (qEnvironmentVariableIsSet("FIND_PRINT_SAVE")) { want.save(QStringLiteral("/tmp/want%1.png").arg(i)); got.save(QStringLiteral("/tmp/got%1.png").arg(i)); QFile::copy(printer.outputFileName(), QStringLiteral("/tmp/printed.pdf")); QFile::copy(dir.filePath(QStringLiteral("engine.pdf")), QStringLiteral("/tmp/engine.pdf")); }
            QCOMPARE(got.size(), want.size());
            // Outlines rasterize a little heavier than hinted fonts, so allow a pixel of slack.
            const auto inkNear = [](const QImage &img, int x, int y) {
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int px = x + dx, py = y + dy;
                        if (px >= 0 && py >= 0 && px < img.width() && py < img.height() && qGray(img.pixel(px, py)) < 128)
                            return true;
                    }
                return false;
            };
            int ink = 0, missing = 0, extra = 0;
            for (int y = 0; y < want.height(); ++y)
                for (int x = 0; x < want.width(); ++x) {
                    const bool a = qGray(want.pixel(x, y)) < 128, b = qGray(got.pixel(x, y)) < 128;
                    ink += a;
                    missing += a && !inkNear(got, x, y);
                    extra += b && !inkNear(want, x, y);
                }
            QVERIFY2(ink > 20 && missing < ink / 20 && extra < ink / 20,
                     qPrintable(QStringLiteral("page %1: ink %2, missing %3, extra %4").arg(i).arg(ink).arg(missing).arg(extra)));
        }
        QVERIFY(qAbs(out->page(0)->pageSizeF().width() - size.width()) < 2);

        // Ink on white paper: the page is mostly white and has some dark pixels.
        const QImage img = out->page(0)->renderToImage(50, 50);
        int dark = 0, light = 0;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x)
                (qGray(img.pixel(x, y)) < 100 ? dark : light) += 1;
        QVERIFY2(dark > 20 && light > dark * 20, qPrintable(QStringLiteral("dark %1, light %2").arg(dark).arg(light)));
        m_doc->setDarkPage(false);

        // Page range and current page.
        QPrinter second(QPrinter::HighResolution);
        second.setOutputFormat(QPrinter::PdfFormat);
        second.setOutputFileName(dir.filePath(QStringLiteral("second.pdf")));
        pages.setUpPrinter(&second);
        second.setPrintRange(QPrinter::CurrentPage);
        QVERIFY(pages.print(&second, 2));
        auto only = Poppler::Document::load(second.outputFileName());
        QCOMPARE(only->numPages(), 1);

        second.setPrintRange(QPrinter::PageRange);
        second.setFromTo(1, 1);
        QCOMPARE(pages.pagesToPrint(&second, 2), QVector<int>{0});
        // Printing to a file is drawn by Qt, not sent to CUPS.
        QVERIFY(pages.lpArguments(&second, 1).isEmpty());
    }

    void lpGetsTheDialogChoices()
    {
        DocumentPrinter::Choices c;
        c.printer = QStringLiteral("Office_Laser");
        c.title = QStringLiteral("Sermon notes");
        c.copies = 2;
        c.sides = 1;
        c.media = QStringLiteral("Letter");
        c.pages = {1};
        c.fitToPage = true;
        QCOMPARE(DocumentPrinter::lpArguments(c, 3, QStringLiteral("/tmp/x.pdf")),
                 (QStringList{QStringLiteral("-d"), QStringLiteral("Office_Laser"), QStringLiteral("-t"), QStringLiteral("Sermon notes"),
                              QStringLiteral("-n"), QStringLiteral("2"), QStringLiteral("-o"), QStringLiteral("collate=true"),
                              QStringLiteral("-o"), QStringLiteral("sides=two-sided-long-edge"), QStringLiteral("-o"),
                              QStringLiteral("media=Letter"), QStringLiteral("-o"), QStringLiteral("fit-to-page"),
                              QStringLiteral("-P"), QStringLiteral("2"), QStringLiteral("--"), QStringLiteral("/tmp/x.pdf")}));
        c.copies = 1;
        c.sides = 0;
        c.grayscale = true;
        c.media.clear();
        c.fitToPage = false;
        c.pages = {0, 1, 2};
        QCOMPARE(DocumentPrinter::lpArguments(c, 3, QStringLiteral("/tmp/x.pdf")),
                 (QStringList{QStringLiteral("-d"), QStringLiteral("Office_Laser"), QStringLiteral("-t"), QStringLiteral("Sermon notes"),
                              QStringLiteral("-o"), QStringLiteral("sides=one-sided"), QStringLiteral("-o"),
                              QStringLiteral("print-color-mode=monochrome"),
                              QStringLiteral("--"), QStringLiteral("/tmp/x.pdf")}));
        c.printer.clear();
        QVERIFY(DocumentPrinter::lpArguments(c, 3, QStringLiteral("/tmp/x.pdf")).isEmpty());
    }

private:
    MainWindow *m_window = nullptr;
    DocumentView *m_view = nullptr;
    FindReplaceBar *m_bar = nullptr;
    LokDocument *m_doc = nullptr;
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    FindPrint test;
    const int rc = QTest::qExec(&test, argc, argv);
    LokEngine::instance().shutdown();
    fflush(nullptr);
    LokEngine::exitNow(rc);
}
#include "find_print.moc"
