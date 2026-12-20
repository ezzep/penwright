// SPDX-License-Identifier: GPL-3.0-or-later
// Headers, footers and page numbers through the real window's Page menu actions and the
// Page Numbers dialog, checked in the engine's own PDF export, page by page.
#include "documentview.h"
#include "headerfooter.h"
#include "lokcommands.h"
#include "lokdocument.h"
#include "lokengine.h"
#include "mainwindow.h"
#include "pagenumberdialog.h"

#include <poppler-qt6.h>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <cstdio>
#include <cstdlib>

namespace
{
QString squashed(QString text)
{
    static const QRegularExpression space(QStringLiteral("\\s+"));
    return text.remove(space);
}
}

class HeaderFooterTest : public QObject
{
    Q_OBJECT

    MainWindow *m_window = nullptr;
    DocumentView *m_view = nullptr;
    LokDocument *m_doc = nullptr;
    QTemporaryDir m_dir;
    int m_exports = 0;

    QAction *action(const char *name) const
    {
        for (QAction *a : m_window->findChildren<QAction *>())
            if (a->objectName() == QLatin1String(name))
                return a;
        return nullptr;
    }

    /// The text of every page of the engine's PDF export, whitespace squeezed.
    QStringList pages()
    {
        const QString pdf = m_dir.filePath(QStringLiteral("out%1.pdf").arg(++m_exports));
        if (!m_doc->saveAs(pdf, QStringLiteral("pdf"), false))
            return {};
        auto doc = Poppler::Document::load(pdf);
        if (!doc)
            return {};
        QStringList result;
        static const QRegularExpression space(QStringLiteral("\\s+"));
        for (int i = 0; i < doc->numPages(); ++i)
            result << doc->page(i)->text(QRectF()).replace(space, QStringLiteral(" ")).trimmed();
        return result;
    }

    /// Waits until the export's pages satisfy @p check; prints them on failure.
    bool waitForPages(const std::function<bool(const QStringList &)> &check)
    {
        QStringList last;
        const bool ok = QTest::qWaitFor([&] {
            last = pages();
            return check(last);
        }, 15000);
        if (!ok)
            qWarning() << "pages:" << last;
        return ok;
    }

    void type(const QString &text)
    {
        QTest::keyClicks(QApplication::focusWidget() ? QApplication::focusWidget() : m_view, text);
    }

    /// Answers the next message box (the "remove header?" question) with @p button.
    void answerNextMessageBox(QMessageBox::StandardButton button)
    {
        QTimer::singleShot(300, this, [button] {
            for (QWidget *w : QApplication::topLevelWidgets())
                if (auto *box = qobject_cast<QMessageBox *>(w); box && box->isVisible())
                    box->button(button)->click();
        });
    }

private Q_SLOTS:
    void initTestCase()
    {
        QSettings().remove(QStringLiteral("PageNumbers"));
        QString error;
        QVERIFY2(LokEngine::instance().start(&error), qPrintable(error));
        m_window = new MainWindow;
        QVERIFY(m_window->load(QString()));
        m_window->resize(1100, 800);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        m_view = m_window->findChild<DocumentView *>();
        QVERIFY(m_view);
        QTest::qWait(1500);
        m_doc = m_view->document();
        QVERIFY(m_doc);
        QTest::mouseClick(m_view->viewport(), Qt::LeftButton, {}, m_view->viewport()->rect().center());
        QTest::qWait(300);
        // Three pages of text.
        type(QStringLiteral("Chapter one"));
        QVERIFY(QTest::qWaitFor([&] { return LokCommands::plainText(m_doc).contains(QLatin1String("Chapter one")); }, 20000));
        m_doc->uno(".uno:InsertPagebreak");
        m_doc->uno(".uno:InsertText", R"({"Text":{"type":"string","value":"Chapter two"}})");
        m_doc->uno(".uno:InsertPagebreak");
        m_doc->uno(".uno:InsertText", R"({"Text":{"type":"string","value":"Chapter three"}})");
        QVERIFY(QTest::qWaitFor([&] { return m_doc->pageCount() == 3; }, 10000));
        for (const char *name : {"page_header", "page_footer", "page_first_different", "page_numbers",
                                 "page_edit_header", "page_edit_footer", "page_back_to_text", "insert_page_number",
                                 "insert_page_count"})
            QVERIFY2(action(name), name);
    }

    void formatSamples()
    {
        using F = HeaderFooter::NumberFormat;
        QCOMPARE(HeaderFooter::formatSample(F::Number, 7, 12), QStringLiteral("7"));
        QCOMPARE(HeaderFooter::formatSample(F::PageNumber, 7, 12), QStringLiteral("Page 7"));
        QCOMPARE(HeaderFooter::formatSample(F::PageOfTotal, 7, 12), QStringLiteral("Page 7 of 12"));
        QCOMPARE(HeaderFooter::formatSample(F::NumberOfTotal, 7, 12), QStringLiteral("7 of 12"));
        QCOMPARE(HeaderFooter::formatSample(F::Dashes, 7, 12), QStringLiteral("- 7 -"));
    }

    void headerOnEveryPage()
    {
        QVERIFY(!action("page_header")->isChecked());
        action("page_header")->trigger(); // turns it on and puts the cursor in it
        QVERIFY2(QTest::qWaitFor([&] { return action("page_header")->isChecked(); }, 10000),
                 qPrintable(QStringLiteral("header state: [%1], page style: [%2]")
                                .arg(m_doc->state(QStringLiteral(".uno:InsertPageHeader")),
                                     m_doc->state(QStringLiteral(".uno:PageStyleName")))));
        type(QStringLiteral("Sermon Notes"));
        QVERIFY(waitForPages([](const QStringList &p) {
            return p.size() == 3 && p[0].startsWith(QLatin1String("Sermon Notes Chapter one"))
                && p[2].startsWith(QLatin1String("Sermon Notes Chapter three"));
        }));
        QVERIFY(QTest::qWaitFor([&] { return action("page_back_to_text")->isEnabled(); }, 5000));
        action("page_back_to_text")->trigger();
        QVERIFY(QTest::qWaitFor([&] { return !action("page_back_to_text")->isEnabled(); }, 5000));
    }

    void pageNumbersInTheFooter()
    {
        m_doc->uno(".uno:GoToStartOfDoc");
        m_doc->uno(".uno:GoToEndOfLine"); // after "Chapter one"
        QTimer::singleShot(300, this, [] {
            auto *dialog = qobject_cast<PageNumberDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->setArea(HeaderFooter::Area::Footer);
            dialog->setAlignment(Qt::AlignHCenter);
            dialog->setFormat(HeaderFooter::NumberFormat::PageOfTotal);
            dialog->setSkipFirstPage(false);
            dialog->accept();
        });
        action("page_numbers")->trigger();
        QVERIFY(waitForPages([](const QStringList &p) {
            return p.size() == 3 && p[0].endsWith(QLatin1String("Page 1 of 3")) && p[1].endsWith(QLatin1String("Page 2 of 3"))
                && p[2].endsWith(QLatin1String("Page 3 of 3"));
        }));
        QVERIFY(QTest::qWaitFor([&] { return action("page_footer")->isChecked(); }, 5000));
        // The cursor is back where it was, and no bookmark is left behind.
        QVERIFY(QTest::qWaitFor([&] { return !HeaderFooter::cursorInHeaderFooter(m_doc); }, 5000));
        type(QStringLiteral("!"));
        QVERIFY(waitForPages([](const QStringList &p) { return p.size() == 3 && p[0].contains(QLatin1String("Chapter one!")); }));
        m_doc->uno(".uno:Undo");
        QVERIFY(waitForPages([](const QStringList &p) { return p.size() == 3 && !p[0].contains(QLatin1String("!")); }));
    }

    void titlePageSkipsTheNumber()
    {
        action("page_first_different")->trigger();
        QVERIFY(waitForPages([](const QStringList &p) {
            return p.size() == 3 && p[0] == QLatin1String("Chapter one") && p[1].startsWith(QLatin1String("Sermon Notes"))
                && p[1].endsWith(QLatin1String("Page 2 of 3"));
        }));
        QVERIFY(action("page_first_different")->isChecked());
        // Footer and header still count as on: they belong to the pages after the title page.
        QVERIFY(QTest::qWaitFor([&] { return action("page_footer")->isChecked() && action("page_header")->isChecked(); }, 5000));

        action("page_first_different")->trigger();
        QVERIFY2(waitForPages([](const QStringList &p) { return p.size() == 3 && p[0].endsWith(QLatin1String("Page 1 of 3")); }),
                 qPrintable(m_doc->state(QStringLiteral(".uno:PageStyleName"))));
        QVERIFY(!action("page_first_different")->isChecked());
    }

    void secondNumberGetsItsOwnLine()
    {
        // The dialog again, into the header, which already has text: the number goes above it.
        QTimer::singleShot(300, this, [] {
            auto *dialog = qobject_cast<PageNumberDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->setArea(HeaderFooter::Area::Header);
            dialog->setAlignment(Qt::AlignRight);
            dialog->setFormat(HeaderFooter::NumberFormat::Dashes);
            dialog->setSkipFirstPage(true);
            dialog->accept();
        });
        action("page_numbers")->trigger();
        QVERIFY(waitForPages([](const QStringList &p) {
            // PDF text extraction loses the spaces in "- 2 -" on the right edge, so ignore spaces.
            return p.size() == 3 && p[0] == QLatin1String("Chapter one")
                && squashed(p[1]).startsWith(QLatin1String("-2-SermonNotesChaptertwo"))
                && squashed(p[2]).startsWith(QLatin1String("-3-SermonNotesChapterthree"));
        }));
        QVERIFY(action("page_first_different")->isChecked());
        // The dialog remembers its choices.
        PageNumberDialog again;
        QCOMPARE(again.area(), HeaderFooter::Area::Header);
        QCOMPARE(again.alignment(), Qt::Alignment(Qt::AlignRight));
        QCOMPARE(again.format(), HeaderFooter::NumberFormat::Dashes);
    }

    void removingAFooterAsksFirst()
    {
        // Cancel keeps it.
        answerNextMessageBox(QMessageBox::Cancel);
        action("page_footer")->trigger();
        QTest::qWait(800);
        QVERIFY(action("page_footer")->isChecked());
        QVERIFY(waitForPages([](const QStringList &p) { return p.size() == 3 && p[1].endsWith(QLatin1String("Page 2 of 3")); }));

        // Yes removes it, numbers and all. LibreOffice's own "delete the footer?" question
        // is answered inside the engine, so nothing hangs.
        answerNextMessageBox(QMessageBox::Yes);
        action("page_footer")->trigger();
        QVERIFY(waitForPages([](const QStringList &p) {
            return p.size() == 3 && !p.join(QLatin1Char(' ')).contains(QLatin1String("of 3"))
                && squashed(p[1]).startsWith(QLatin1String("-2-SermonNotes"));
        }));
        QVERIFY(QTest::qWaitFor([&] { return !action("page_footer")->isChecked(); }, 5000));
    }

    void goToFooterTurnsItOn()
    {
        action("page_edit_footer")->trigger();
        QVERIFY(QTest::qWaitFor([&] { return action("page_footer")->isChecked(); }, 10000));
        action("insert_page_number")->trigger();
        type(QStringLiteral(" / "));
        action("insert_page_count")->trigger();
        QVERIFY(waitForPages([](const QStringList &p) { return p.size() == 3 && squashed(p[2]).endsWith(QLatin1String("3/3")); }));
    }

    void savedInTheFile_data()
    {
        QTest::addColumn<QString>("format");
        QTest::newRow("odt") << QStringLiteral("odt");
        QTest::newRow("docx") << QStringLiteral("docx");
    }

    void savedInTheFile()
    {
        QFETCH(QString, format);
        const QString file = m_dir.filePath(QStringLiteral("headers.") + format);
        QVERIFY(m_doc->saveAs(file, format, false));
        auto reopened = LokDocument::open(file);
        QVERIFY(reopened);
        const QString pdf = m_dir.filePath(QStringLiteral("reopened-%1.pdf").arg(format));
        QVERIFY(reopened->saveAs(pdf, QStringLiteral("pdf"), false));
        auto doc = Poppler::Document::load(pdf);
        QVERIFY(doc && doc->numPages() == 3);
        const QString last = doc->page(2)->text(QRectF()).simplified();
        QVERIFY2(squashed(last).startsWith(QLatin1String("-3-SermonNotes")) && squashed(last).endsWith(QLatin1String("3/3")),
                 qPrintable(last));
        QVERIFY(!doc->page(0)->text(QRectF()).contains(QLatin1String("Sermon")));
        // The bookmark that keeps the cursor's place is gone again.
        const QString html = m_dir.filePath(QStringLiteral("reopened-%1.html").arg(format));
        QVERIFY(reopened->saveAs(html, QStringLiteral("html"), false));
        QFile htmlFile(html);
        QVERIFY(htmlFile.open(QIODevice::ReadOnly));
        const QByteArray markup = htmlFile.readAll();
        QVERIFY(markup.contains("Chapter three"));
        QVERIFY(!markup.contains("__PenwrightCursor"));
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("PenwrightTest"));
    app.setApplicationName(QStringLiteral("header_footer"));
    HeaderFooterTest test;
    const int result = QTest::qExec(&test, argc, argv);
    LokEngine::instance().shutdown();
    std::fflush(nullptr);
    LokEngine::exitNow(result);
}

#include "header_footer.moc"
