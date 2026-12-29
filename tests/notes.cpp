// SPDX-License-Identifier: GPL-3.0-or-later
// Footnotes and endnotes through the real window's actions and the note dialog, checked in
// the engine's own PDF export, page by page.
#include "documentview.h"
#include "headerfooter.h"
#include "lokcommands.h"
#include "lokdocument.h"
#include "lokengine.h"
#include "mainwindow.h"
#include "notedialog.h"
#include "notes.h"

#include <poppler-qt6.h>

#include <QAction>
#include <QApplication>
#include <QLineEdit>
#include <QRadioButton>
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

QStringList pdfPages(const QString &pdf)
{
    auto doc = Poppler::Document::load(pdf);
    if (!doc)
        return {};
    QStringList result;
    for (int i = 0; i < doc->numPages(); ++i)
        result << squashed(doc->page(i)->text(QRectF()));
    return result;
}
}

class NotesTest : public QObject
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

    /// The text of every page of the engine's PDF export, with all whitespace removed
    /// (PDF text extraction is unreliable about spaces next to raised note numbers).
    QStringList pages()
    {
        const QString pdf = m_dir.filePath(QStringLiteral("out%1.pdf").arg(++m_exports));
        if (!m_doc->saveAs(pdf, QStringLiteral("pdf"), false))
            return {};
        return pdfPages(pdf);
    }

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

    bool waitInNote(Notes::Kind expected)
    {
        Notes::Kind kind;
        const bool ok = QTest::qWaitFor([&] { return Notes::cursorInNote(m_doc, &kind) && kind == expected; }, 10000);
        if (!ok)
            qWarning() << "style:" << m_doc->state(QStringLiteral(".uno:StyleApply"))
                       << "page style:" << m_doc->state(QStringLiteral(".uno:PageStyleName"))
                       << "footnote:" << m_doc->state(QStringLiteral(".uno:InsertFootnote"));
        return ok;
    }

    bool waitInText()
    {
        return QTest::qWaitFor([&] { return Notes::canInsert(m_doc) && !Notes::cursorInNote(m_doc); }, 10000);
    }

    void type(const QString &text)
    {
        QTest::keyClicks(QApplication::focusWidget() ? QApplication::focusWidget() : m_view, text);
    }

    /// Types @p text and waits until the engine has it (typed keys are queued).
    bool typeAndWait(const QString &text, const QString &expectedInPdf)
    {
        type(text);
        return waitForPages([&](const QStringList &p) { return p.join(QString()).contains(expectedInPdf); });
    }

private Q_SLOTS:
    void initTestCase()
    {
        QSettings().remove(QStringLiteral("Notes"));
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
        for (const char *name : {"insert_footnote", "insert_endnote", "insert_note_dialog", "notes_toggle", "notes_next",
                                 "notes_previous", "page_back_to_text"})
            QVERIFY2(action(name), name);
        QCOMPARE(action("insert_footnote")->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_F));
        QCOMPARE(action("insert_endnote")->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_D));
        QVERIFY(typeAndWait(QStringLiteral("Blessed are the poor"), QStringLiteral("Blessedarethepoor")));
    }

    void footnoteAtTheBottomOfThePage()
    {
        QVERIFY(waitInText());
        QVERIFY(action("insert_footnote")->isEnabled());
        QVERIFY(!action("page_back_to_text")->isEnabled());
        action("insert_footnote")->trigger(); // the cursor goes into the note
        QVERIFY(waitInNote(Notes::Kind::Footnote));
        QVERIFY(QTest::qWaitFor([&] { return action("page_back_to_text")->isEnabled(); }, 5000));
        // No notes inside notes, and the cursor isn't taken for being in a footer.
        QVERIFY(!action("insert_footnote")->isEnabled());
        QVERIFY(!action("insert_endnote")->isEnabled());
        QVERIFY(!HeaderFooter::cursorInHeaderFooter(m_doc));
        QCOMPARE(action("notes_toggle")->text().remove(QLatin1Char('&')), QStringLiteral("Back to Reference"));
        QVERIFY(typeAndWait(QStringLiteral("See Luke 6:20."), QStringLiteral("SeeLuke6:20.")));

        // Back to Text returns to just after the mark, so typing carries on there.
        action("page_back_to_text")->trigger();
        QVERIFY(waitInText());
        QVERIFY(QTest::qWaitFor([&] { return !action("page_back_to_text")->isEnabled(); }, 5000));
        QCOMPARE(action("notes_toggle")->text().remove(QLatin1Char('&')), QStringLiteral("Go to Note"));
        type(QStringLiteral(" in spirit."));
        QVERIFY(waitForPages([](const QStringList &p) {
            return p.size() == 1 && p[0].startsWith(QLatin1String("Blessedarethepoor1inspirit."))
                && p[0].endsWith(QLatin1String("1SeeLuke6:20."));
        }));
    }

    void secondFootnoteIsNumberedTwo()
    {
        QVERIFY(typeAndWait(QStringLiteral(" Blessed are the meek"), QStringLiteral("Blessedarethemeek")));
        action("insert_footnote")->trigger();
        QVERIFY(waitInNote(Notes::Kind::Footnote));
        QVERIFY(typeAndWait(QStringLiteral("Psalm 37:11."), QStringLiteral("Psalm37:11.")));
        action("page_back_to_text")->trigger();
        QVERIFY(waitInText());
        type(QStringLiteral("."));
        QVERIFY(waitForPages([](const QStringList &p) {
            return p.size() == 1 && p[0].contains(QLatin1String("Blessedarethemeek2."))
                && p[0].endsWith(QLatin1String("1SeeLuke6:20.2Psalm37:11."));
        }));
    }

    void endnoteWithACustomMark()
    {
        QTimer::singleShot(300, this, [] {
            auto *dialog = qobject_cast<NoteDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QCOMPARE(dialog->kind(), Notes::Kind::Footnote); // the default
            dialog->setKind(Notes::Kind::Endnote);
            dialog->setMark(QStringLiteral("*"));
            dialog->accept();
        });
        action("insert_note_dialog")->trigger();
        QVERIFY(waitInNote(Notes::Kind::Endnote));
        QVERIFY(typeAndWait(QStringLiteral("Matthew 5 is the Sermon on the Mount."), QStringLiteral("SermonontheMount.")));
        // Endnotes get pages of their own at the end.
        QVERIFY(waitForPages([](const QStringList &p) {
            return p.size() == 2 && p[0].contains(QLatin1String("Blessedarethemeek2.*"))
                && p[1] == QLatin1String("*Matthew5istheSermonontheMount.");
        }));
        action("page_back_to_text")->trigger();
        QVERIFY(waitInText());
        // The dialog remembers the kind, and opens with automatic numbering.
        NoteDialog again;
        QCOMPARE(again.kind(), Notes::Kind::Endnote);
        QVERIFY(again.mark().isEmpty());
    }

    void customFootnoteMark()
    {
        QTimer::singleShot(300, this, [] {
            auto *dialog = qobject_cast<NoteDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->setKind(Notes::Kind::Footnote);
            dialog->findChild<QRadioButton *>(QStringLiteral("custom"))->setChecked(true);
            dialog->findChild<QLineEdit *>(QStringLiteral("mark"))->setText(QStringLiteral("†"));
            QCOMPARE(dialog->mark(), QStringLiteral("†"));
            dialog->accept();
        });
        action("insert_note_dialog")->trigger();
        QVERIFY(waitInNote(Notes::Kind::Footnote));
        QVERIFY(typeAndWait(QStringLiteral("KJV reading."), QStringLiteral("KJVreading.")));
        action("page_back_to_text")->trigger();
        QVERIFY(waitInText());
        QVERIFY(waitForPages([](const QStringList &p) {
            // Automatic numbers skip the custom mark.
            return p.size() == 2 && p[0].contains(QStringLiteral("2.*†"))
                && p[0].endsWith(QStringLiteral("2Psalm37:11.†KJVreading."));
        }));
    }

    void nextAndPreviousNote()
    {
        m_doc->uno(".uno:GoToStartOfDoc", {}, true);
        action("notes_next")->trigger(); // now just before mark 1
        type(QStringLiteral("["));
        QVERIFY(waitForPages([](const QStringList &p) { return !p.isEmpty() && p[0].startsWith(QLatin1String("Blessedarethepoor[1inspirit")); }));
        action("notes_next")->trigger();
        type(QStringLiteral("("));
        QVERIFY(waitForPages([](const QStringList &p) { return !p.isEmpty() && p[0].contains(QLatin1String("meek(2.")); }));
        action("notes_previous")->trigger();
        type(QStringLiteral("{"));
        QVERIFY(waitForPages([](const QStringList &p) { return !p.isEmpty() && p[0].contains(QLatin1String("[{1inspirit")); }));
        for (int i = 0; i < 3; ++i)
            m_doc->uno(".uno:Undo", {}, true);
        QVERIFY(waitForPages([](const QStringList &p) {
            return !p.isEmpty() && p[0].startsWith(QLatin1String("Blessedarethepoor1inspirit.")) && !p[0].contains(QLatin1String("("));
        }));
    }

    void toggleBetweenNoteAndMark()
    {
        m_doc->uno(".uno:GoToStartOfDoc", {}, true);
        action("notes_next")->trigger();
        QVERIFY(waitInText());
        action("notes_toggle")->trigger(); // into note 1
        QVERIFY(waitInNote(Notes::Kind::Footnote));
        m_doc->uno(".uno:GoToEndOfPara", {}, true);
        type(QStringLiteral(" Compare Isaiah 61:1."));
        QVERIFY(waitForPages([](const QStringList &p) { return !p.isEmpty() && p[0].contains(QLatin1String("1SeeLuke6:20.CompareIsaiah61:1.2Psalm")); }));
        action("notes_toggle")->trigger(); // back, after mark 1
        QVERIFY(waitInText());
        type(QStringLiteral("!"));
        QVERIFY(waitForPages([](const QStringList &p) { return !p.isEmpty() && p[0].startsWith(QLatin1String("Blessedarethepoor1!inspirit")); }));
        m_doc->uno(".uno:Undo", {}, true);
        QVERIFY(waitForPages([](const QStringList &p) { return !p.isEmpty() && p[0].startsWith(QLatin1String("Blessedarethepoor1inspirit")); }));
    }

    void headersAreStillHeaders()
    {
        // In a header, notes can't be inserted and Back to Text leaves the header, not a note.
        action("page_edit_header")->trigger();
        QVERIFY(QTest::qWaitFor([&] { return HeaderFooter::cursorInHeaderFooter(m_doc); }, 10000));
        QVERIFY(!Notes::cursorInNote(m_doc));
        QVERIFY(QTest::qWaitFor([&] { return !action("insert_footnote")->isEnabled() && action("page_back_to_text")->isEnabled(); }, 5000));
        action("insert_footnote")->trigger(); // disabled: does nothing
        type(QStringLiteral("Beatitudes"));
        QVERIFY(waitForPages([](const QStringList &p) { return p.size() == 2 && p[0].startsWith(QLatin1String("BeatitudesBlessed")); }));
        action("page_back_to_text")->trigger();
        QVERIFY(waitInText());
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
        const QString file = m_dir.filePath(QStringLiteral("notes.") + format);
        QVERIFY(m_doc->saveAs(file, format, false));
        auto reopened = LokDocument::open(file);
        QVERIFY(reopened);
        const QString pdf = m_dir.filePath(QStringLiteral("reopened-%1.pdf").arg(format));
        QVERIFY(reopened->saveAs(pdf, QStringLiteral("pdf"), false));
        const QStringList p = pdfPages(pdf);
        QVERIFY2(!p.isEmpty(), qPrintable(pdf));
        QVERIFY2(p[0].contains(QLatin1String("1SeeLuke6:20.CompareIsaiah61:1.2Psalm37:11.")), qPrintable(p[0]));
        QVERIFY2(p[0].contains(QStringLiteral("†KJVreading.")), qPrintable(p[0]));
        if (format == QLatin1String("odt")) {
            QVERIFY2(p.size() == 2, qPrintable(p.join(QLatin1Char('|'))));
            QVERIFY2(p[1].endsWith(QLatin1String("*Matthew5istheSermonontheMount.")), qPrintable(p[1]));
        } else {
            // Word files have no endnote pages: LibreOffice 26 puts reopened .docx endnotes
            // right after the text instead (24 still gives them a page), so only check they're kept.
            QVERIFY2(p.join(QString()).contains(QLatin1String("*Matthew5istheSermonontheMount.")), qPrintable(p.join(QLatin1Char('|'))));
        }
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("PenwrightTest"));
    app.setApplicationName(QStringLiteral("notes"));
    NotesTest test;
    const int result = QTest::qExec(&test, argc, argv);
    LokEngine::instance().shutdown();
    std::fflush(nullptr);
    LokEngine::exitNow(result);
}

#include "notes.moc"
