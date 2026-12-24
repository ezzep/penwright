// SPDX-License-Identifier: GPL-3.0-or-later
// Comments and tracked changes through the real window: the menu actions, the cards beside
// the page, and what ends up in saved files.
#include "documentview.h"
#include "lokcommands.h"
#include "lokdocument.h"
#include "lokengine.h"
#include "mainwindow.h"
#include "review.h"
#include "reviewmargin.h"

#include <QAction>
#include <QApplication>
#include <QFrame>
#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <cstdio>

class ReviewTest : public QObject
{
    Q_OBJECT

    MainWindow *m_window = nullptr;
    DocumentView *m_view = nullptr;
    ReviewMargin *m_margin = nullptr;
    LokDocument *m_doc = nullptr;
    QTemporaryDir m_dir;
    double m_firstZoom = 0;

    QAction *action(const char *name) const
    {
        for (QAction *a : m_window->findChildren<QAction *>())
            if (a->objectName() == QLatin1String(name))
                return a;
        return nullptr;
    }

    QVector<QFrame *> cards() const
    {
        QVector<QFrame *> result;
        for (QFrame *f : m_margin->findChildren<QFrame *>(QStringLiteral("reviewCard"), Qt::FindDirectChildrenOnly))
            if (f->isVisible())
                result.append(f);
        std::sort(result.begin(), result.end(), [](QFrame *a, QFrame *b) { return a->y() < b->y(); });
        return result;
    }

    static QString textOf(QWidget *card)
    {
        QStringList parts;
        for (QLabel *label : card->findChildren<QLabel *>())
            parts << label->text();
        return parts.join(QLatin1Char('|'));
    }

    QFrame *cardWith(const QString &text) const
    {
        for (QFrame *card : cards())
            if (textOf(card).contains(text))
                return card;
        return nullptr;
    }

    bool waitForCard(const QString &text)
    {
        const bool ok = QTest::qWaitFor([&] { return cardWith(text) != nullptr; }, 10000);
        if (!ok) {
            for (QFrame *card : cards())
                qWarning() << "card:" << textOf(card);
        }
        return ok;
    }

    /// Clicks a card's own area (its left edge, where there are no buttons).
    void clickCard(const QString &text)
    {
        QFrame *card = cardWith(text);
        QVERIFY2(card, qPrintable(text));
        QTest::mouseClick(card, Qt::LeftButton, {}, QPoint(4, card->height() / 2));
    }

    void clickIn(const QString &cardText, const char *button)
    {
        QFrame *card = cardWith(cardText);
        QVERIFY2(card, qPrintable(cardText));
        auto *b = card->findChild<QToolButton *>(QString::fromLatin1(button));
        QVERIFY2(b, button);
        QTest::mouseClick(b, Qt::LeftButton);
    }

    QPlainTextEdit *editor() const { return m_margin->findChild<QPlainTextEdit *>(QStringLiteral("commentText")); }

    QString text() const { return LokCommands::plainText(m_doc).simplified(); }
    bool waitForText(const QString &expected)
    {
        QString last;
        const bool ok = QTest::qWaitFor([&] { return (last = text()) == expected; }, 10000);
        if (!ok)
            qWarning() << "text:" << last << "expected:" << expected;
        return ok;
    }

    void type(const QString &words) { QTest::keyClicks(m_view, words); }

    void select(const QString &words)
    {
        LokCommands::SearchOptions options;
        options.text = words;
        options.matchCase = true;
        LokCommands::search(m_doc, options, LokCommands::SearchCommand::Find);
        QVERIFY2(QTest::qWaitFor([&] { return QString::fromUtf8(m_doc->selection("text/plain;charset=utf-8")) == words; }, 10000), qPrintable(words));
    }

    void shot(const char *name)
    {
        if (qEnvironmentVariableIsSet("PENWRIGHT_TEST_SHOTS"))
            m_window->grab().save(qEnvironmentVariable("PENWRIGHT_TEST_SHOTS") + QLatin1Char('/') + QLatin1String(name) + QStringLiteral(".png"));
    }

private Q_SLOTS:
    void initTestCase()
    {
        QSettings().clear();
        Review::setAuthorName(QStringLiteral("Test Writer"));
        QString error;
        QVERIFY2(LokEngine::instance().start(&error), qPrintable(error));
        m_window = new MainWindow;
        QVERIFY(m_window->load(QString()));
        m_window->resize(1300, 850);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        m_view = m_window->findChild<DocumentView *>();
        m_margin = m_window->findChild<ReviewMargin *>();
        QVERIFY(m_view && m_margin);
        m_doc = m_view->document();
        QTest::qWait(1500);
        m_view->setFocus();
        type(QStringLiteral("Blessed are the poor in spirit, for theirs is the kingdom."));
        QVERIFY(waitForText(QStringLiteral("Blessed are the poor in spirit, for theirs is the kingdom.")));
        // Nothing to show yet, so no strip.
        QVERIFY(m_margin->isHidden());
        QVERIFY(!action("review_accept")->isEnabled());
        QVERIFY(!action("review_comment_next")->isEnabled());
        m_firstZoom = m_view->zoom();
    }

    void addAComment()
    {
        select(QStringLiteral("poor in spirit"));
        QVERIFY(action("review_comment")->isEnabled());
        action("review_comment")->trigger();
        QVERIFY(editor()->isVisible());
        QTRY_VERIFY(editor()->hasFocus());
        // An empty comment can't be saved.
        QVERIFY(!m_margin->findChild<QPushButton *>(QStringLiteral("commentSave"))->isEnabled());
        QTest::keyClicks(editor(), QStringLiteral("Compare Luke 6:20 <b>"));
        QTest::keyClick(editor(), Qt::Key_B, Qt::ControlModifier); // must not make the document bold
        QTest::keyClick(editor(), Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(waitForCard(QStringLiteral("Compare Luke 6:20 <b>")));
        QVERIFY(!m_margin->isWriting());
        QVERIFY(m_view->hasFocus());
        const auto comments = Review::comments(m_doc);
        QCOMPARE(comments.size(), 1);
        QCOMPARE(comments[0].author, QStringLiteral("Test Writer"));
        QCOMPARE(comments[0].text, QStringLiteral("Compare Luke 6:20 <b>"));
        QVERIFY(comments[0].when.isValid());
        QVERIFY(qAbs(comments[0].when.secsTo(QDateTime::currentDateTime())) < 120);
        QVERIFY(!comments[0].ranges.isEmpty()); // it covers the selected words
        QVERIFY(comments[0].ranges[0].width() > 500);
        QVERIFY(action("review_comment_next")->isEnabled());
        QVERIFY(m_doc->state(QStringLiteral(".uno:Bold")) != QLatin1String("true"));
        // The card is level with its text.
        QFrame *card = cardWith(QStringLiteral("Luke"));
        QVERIFY(qAbs(card->y() - m_view->twipsToView(comments[0].anchor).top()) < 30);
        shot("comment");
    }

    void clickingBackSaves()
    {
        select(QStringLiteral("kingdom"));
        action("review_comment")->trigger();
        QTRY_VERIFY(editor()->hasFocus());
        QTest::keyClicks(editor(), QStringLiteral("Which kingdom?"));
        // Click at the start of the line: the comment still belongs to "kingdom".
        const QPoint start = m_view->twipsToView(QRect(1450, 1500, 1, 1)).topLeft().toPoint();
        QTest::mouseClick(m_view->viewport(), Qt::LeftButton, {}, start);
        QVERIFY(waitForCard(QStringLiteral("Which kingdom?")));
        const auto comments = Review::comments(m_doc);
        QCOMPARE(comments.size(), 2);
        const Review::Comment &c = comments[0].text.startsWith(QLatin1Char('W')) ? comments[0] : comments[1];
        QVERIFY(!c.ranges.isEmpty() && c.ranges[0].x() > 4000);
        // Typing goes to the document again.
        QTRY_VERIFY(m_view->hasFocus());
        QTest::qWait(200);
        QTest::keyClick(m_view, Qt::Key_End);
        QTest::qWait(300); // the engine moves the cursor a moment later than it takes letters
        type(QStringLiteral(" Amen."));
        QVERIFY(waitForText(QStringLiteral("Blessed are the poor in spirit, for theirs is the kingdom. Amen.")));
    }

    void escapeCancels()
    {
        action("review_comment")->trigger();
        QTRY_VERIFY(editor()->hasFocus());
        QTest::keyClicks(editor(), QStringLiteral("never mind"));
        QTest::keyClick(editor(), Qt::Key_Escape);
        QVERIFY(!m_margin->isWriting());
        QTest::qWait(600);
        QCOMPARE(Review::comments(m_doc).size(), 2);
    }

    void replyEditResolve()
    {
        clickCard(QStringLiteral("Luke"));
        clickIn(QStringLiteral("Luke"), "replyComment");
        QTRY_VERIFY(editor()->hasFocus());
        QTest::keyClicks(editor(), QStringLiteral("And Isaiah 61"));
        QTest::mouseClick(m_margin->findChild<QPushButton *>(QStringLiteral("commentSave")), Qt::LeftButton);
        QVERIFY(waitForCard(QStringLiteral("And Isaiah 61")));
        auto comments = Review::comments(m_doc);
        QCOMPARE(comments.size(), 3);
        QCOMPARE(m_margin->commentCount(), 2); // conversations
        // The reply is on the same card, under the same name.
        QVERIFY(textOf(cardWith(QStringLiteral("Isaiah"))).contains(QStringLiteral("Luke")));
        for (const auto &c : comments)
            QCOMPARE(c.author, QStringLiteral("Test Writer"));

        clickCard(QStringLiteral("Luke"));
        auto *menuButton = cardWith(QStringLiteral("Luke"))->findChild<QToolButton *>(QStringLiteral("commentMenu"));
        QVERIFY(menuButton);
        menuButton->menu()->actions().at(0)->trigger(); // Edit
        QTRY_VERIFY(editor()->hasFocus());
        QCOMPARE(editor()->toPlainText(), QStringLiteral("Compare Luke 6:20 <b>"));
        editor()->selectAll();
        QTest::keyClicks(editor(), QStringLiteral("See Luke 6"));
        QTest::keyClick(editor(), Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(waitForCard(QStringLiteral("See Luke 6")));
        QVERIFY(textOf(cardWith(QStringLiteral("See Luke 6"))).contains(QStringLiteral("Isaiah")));

        clickCard(QStringLiteral("See Luke 6"));
        shot("reply");
        clickIn(QStringLiteral("See Luke 6"), "resolveComment");
        QVERIFY(waitForCard(QStringLiteral("Resolved")));
        clickCard(QStringLiteral("Resolved"));
        clickIn(QStringLiteral("Resolved"), "resolveComment");
        QTRY_VERIFY(!cardWith(QStringLiteral("Resolved")));
    }

    void trackChanges()
    {
        action("review_track")->trigger();
        QTRY_VERIFY(action("review_track")->isChecked());
        QTRY_VERIFY(m_window->findChild<QLabel *>(QStringLiteral("trackingLabel"))->isVisible());
        m_view->setFocus();
        m_doc->uno(".uno:GoToEndOfDoc", {}, true);
        type(QStringLiteral(" Rejoice!"));
        QVERIFY(waitForCard(QStringLiteral("Added: Rejoice!")));
        select(QStringLiteral("theirs"));
        m_doc->uno(".uno:Delete", {}, true);
        QVERIFY(waitForCard(QStringLiteral("Deleted: theirs")));
        select(QStringLiteral("Blessed"));
        action("format_italic")->trigger();
        QVERIFY(waitForCard(QStringLiteral("Formatting changed")));
        const auto changes = Review::changes(m_doc);
        QCOMPARE(changes.size(), 3);
        for (const auto &c : changes)
            QCOMPARE(c.author, QStringLiteral("Test Writer"));
        QVERIFY(action("review_accept")->isEnabled());
        shot("changes");
        // No two cards overlap.
        const auto all = cards();
        QCOMPARE(all.size(), 5);
        for (int i = 1; i < all.size(); ++i)
            QVERIFY(all[i]->y() >= all[i - 1]->geometry().bottom());
    }

    void commentsAreNotChanges()
    {
        // LibreOffice would track adding and deleting comments; Penwright doesn't want that.
        select(QStringLiteral("Amen"));
        action("review_comment")->trigger();
        QTRY_VERIFY(editor()->hasFocus());
        QTest::keyClicks(editor(), QStringLiteral("Cut this?"));
        QTest::keyClick(editor(), Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(waitForCard(QStringLiteral("Cut this?")));
        QTest::qWait(500);
        QCOMPARE(Review::changes(m_doc).size(), 3);
        QVERIFY(action("review_track")->isChecked());
        clickCard(QStringLiteral("Cut this?"));
        cardWith(QStringLiteral("Cut this?"))->findChild<QToolButton *>(QStringLiteral("commentMenu"))->menu()->actions().at(1)->trigger();
        QTRY_VERIFY(!cardWith(QStringLiteral("Cut this?")));
        QCOMPARE(Review::comments(m_doc).size(), 3);
        QCOMPARE(Review::changes(m_doc).size(), 3);
        QTest::qWait(500);
        QVERIFY(action("review_track")->isChecked());
        m_doc->uno(".uno:Undo", {}, true);
        QVERIFY(waitForCard(QStringLiteral("Cut this?")));
        clickCard(QStringLiteral("Cut this?"));
        cardWith(QStringLiteral("Cut this?"))->findChild<QToolButton *>(QStringLiteral("commentMenu"))->menu()->actions().at(1)->trigger();
        QTRY_VERIFY(!cardWith(QStringLiteral("Cut this?")));
    }

    void steppingThrough()
    {
        m_view->setFocus();
        m_doc->uno(".uno:GoToStartOfDoc", {}, true);
        QTest::qWait(300);
        QStringList seen;
        for (int i = 0; i < 4; ++i) {
            action("review_change_next")->trigger();
            QTest::qWait(300);
            for (const auto &c : Review::changes(m_doc))
                if (m_margin->activeKey() == QStringLiteral("r%1").arg(c.id))
                    seen << (c.kind == Review::Change::Kind::Format ? QStringLiteral("format") : c.text.trimmed());
        }
        // The cursor starts inside the first one; after the last comes the first again.
        QCOMPARE(seen.join(QLatin1Char('|')), QStringLiteral("theirs|Rejoice!|format|theirs"));
        action("review_change_previous")->trigger();
        QTest::qWait(300);
        QCOMPARE(QString::fromUtf8(m_doc->selection("text/plain;charset=utf-8")), QStringLiteral("Blessed"));
        action("review_comment_next")->trigger();
        action("review_comment_previous")->trigger();
        QVERIFY(!m_margin->isWriting());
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
        const QString file = m_dir.filePath(QStringLiteral("review.") + format);
        QVERIFY(m_doc->saveAs(file, format, false));
        MainWindow again;
        again.resize(1300, 850);
        QVERIFY(again.load(file));
        again.show();
        LokDocument *doc = again.findChild<DocumentView *>()->document();
        auto *margin = again.findChild<ReviewMargin *>();
        QTRY_COMPARE_WITH_TIMEOUT(margin->commentCount(), 2, 10000);
        QVERIFY(!margin->isHidden());
        const auto comments = Review::comments(doc);
        QCOMPARE(comments.size(), 3);
        QStringList words;
        int replies = 0;
        for (const auto &c : comments) {
            words << c.text;
            replies += c.thread != c.id;
            QCOMPARE(c.author, QStringLiteral("Test Writer"));
            QVERIFY(c.when.isValid());
        }
        words.sort();
        QCOMPARE(words, (QStringList{QStringLiteral("And Isaiah 61"), QStringLiteral("See Luke 6"), QStringLiteral("Which kingdom?")}));
        QCOMPARE(replies, 1);
        const auto changes = Review::changes(doc);
        QCOMPARE(changes.size(), 3);
        // A document that was tracking changes still is, and says so.
        QTRY_VERIFY_WITH_TIMEOUT(Review::isTracking(doc), 10000);
        QTRY_VERIFY(again.findChild<QLabel *>(QStringLiteral("trackingLabel"))->isVisible());
        QVERIFY(!again.isWindowModified());
        again.hide();
        m_window->activateWindow();
        QTRY_VERIFY(m_window->isActiveWindow());
    }

    void showAndHideMarks()
    {
        const auto width = [this] {
            for (const auto &c : Review::changes(m_doc))
                if (c.kind == Review::Change::Kind::Delete)
                    return c.ranges.isEmpty() ? 0 : c.ranges[0].width();
            return -1;
        };
        QVERIFY(width() > 100);
        action("review_show_marks")->trigger();
        QTRY_VERIFY(width() <= 1);
        QTRY_VERIFY(!action("review_show_marks")->isChecked());
        action("review_show_marks")->trigger();
        QTRY_VERIFY(width() > 100);
        QTRY_VERIFY(action("review_show_marks")->isChecked());
    }

    void acceptAndReject()
    {
        clickIn(QStringLiteral("Deleted: theirs"), "rejectChange"); // the word comes back
        QTRY_VERIFY(!cardWith(QStringLiteral("Deleted: theirs")));
        QCOMPARE(m_margin->changeCount(), 2);
        QCOMPARE(text(), QStringLiteral("Blessed are the poor in spirit, for theirs is the kingdom. Amen. Rejoice!"));
        clickIn(QStringLiteral("Added: Rejoice!"), "acceptChange");
        QTRY_VERIFY(!cardWith(QStringLiteral("Added: Rejoice!")));
        QCOMPARE(m_margin->changeCount(), 1);
        // From the menu: the change at the cursor.
        clickCard(QStringLiteral("Formatting changed"));
        QTest::qWait(300);
        action("review_reject")->trigger();
        QTRY_COMPARE(m_margin->changeCount(), 0);
        QTRY_VERIFY(!action("review_accept")->isEnabled());
        m_doc->uno(".uno:Undo", {}, true);
        QTRY_COMPARE(m_margin->changeCount(), 1);
        action("review_accept_all")->trigger();
        QTRY_COMPARE(m_margin->changeCount(), 0);
        action("review_track")->trigger();
        QTRY_VERIFY(!action("review_track")->isChecked());
    }

    void savingKeepsTheCommentBeingTyped()
    {
        const QString file = m_dir.filePath(QStringLiteral("draft.odt"));
        select(QStringLiteral("spirit"));
        action("review_comment")->trigger();
        QTRY_VERIFY(editor()->hasFocus());
        QTest::keyClicks(editor(), QStringLiteral("Not finished"));
        QVERIFY(m_margin->commitDraft()); // what Save, Print and closing do first
        QVERIFY(m_doc->saveAs(file, QStringLiteral("odt"), false));
        auto reopened = LokDocument::open(file);
        QVERIFY(reopened);
        QTRY_COMPARE(Review::comments(reopened.get()).size(), 4);
    }

    void changingYourName()
    {
        m_doc->setAuthor(QStringLiteral("Someone Else"));
        m_view->setFocus();
        select(QStringLiteral("Rejoice"));
        Review::addComment(m_doc, QStringLiteral("New name"));
        QVERIFY(waitForCard(QStringLiteral("New name")));
        QVERIFY(textOf(cardWith(QStringLiteral("New name"))).contains(QStringLiteral("Someone Else")));
    }

    void thePageMakesRoom()
    {
        const QSize size = m_window->size();
        m_window->resize(1700, 850);
        QTRY_VERIFY(m_view->pageFits());
        QVERIFY(m_view->zoom() <= m_firstZoom);
        m_window->resize(2400, 850);
        QTRY_COMPARE(m_view->zoom(), m_firstZoom); // room for everything at full size
        m_view->setZoom(1.5); // the user's own choice stays
        m_window->resize(1700, 850);
        QTest::qWait(200);
        QCOMPARE(m_view->zoom(), 1.5);
        m_view->setZoom(m_firstZoom);
        m_window->resize(size);
        QTest::qWait(200);
    }

    void hidingAndDeletingAll()
    {
        QVERIFY(!m_margin->isHidden());
        action("view_show_review")->trigger();
        QVERIFY(m_margin->isHidden());
        QCOMPARE(m_view->zoom(), m_firstZoom);
        action("view_show_review")->trigger();
        QVERIFY(!m_margin->isHidden());
        action("review_comments_delete")->trigger();
        QTRY_VERIFY(m_margin->isHidden()); // nothing left to show
        QCOMPARE(Review::comments(m_doc).size(), 0);
        QVERIFY(!action("review_comment_next")->isEnabled());
        QCOMPARE(m_view->zoom(), m_firstZoom);
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("PenwrightTest"));
    app.setApplicationName(QStringLiteral("review"));
    ReviewTest test;
    const int result = QTest::qExec(&test, argc, argv);
    LokEngine::instance().shutdown();
    std::fflush(nullptr);
    LokEngine::exitNow(result);
}

#include "review.moc"
