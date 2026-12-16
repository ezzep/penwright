// SPDX-License-Identifier: GPL-3.0-or-later
#include "findreplacebar.h"
#include "i18n.h"
#include "lokdocument.h"

#include <QAction>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QToolButton>

namespace
{
const QString MatchCaseKey = QStringLiteral("FindReplace/matchCase");
const QString WholeWordsKey = QStringLiteral("FindReplace/wholeWords");
const QString RegexKey = QStringLiteral("FindReplace/regularExpression");

/// Enter runs @p enter, Shift+Enter runs @p shiftEnter.
class EnterFilter : public QObject
{
public:
    EnterFilter(QObject *parent, std::function<void()> enter, std::function<void()> shiftEnter)
        : QObject(parent), m_enter(std::move(enter)), m_shiftEnter(std::move(shiftEnter))
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
                (key->modifiers() & Qt::ShiftModifier ? m_shiftEnter : m_enter)();
                return true;
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    std::function<void()> m_enter;
    std::function<void()> m_shiftEnter;
};
}

FindReplaceBar::FindReplaceBar(QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("findReplaceBar"));
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);

    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(6, 3, 6, 3);
    row->setSpacing(4);

    auto *findLabel = new QLabel(i18n("&Find:"), this);
    m_find = new QLineEdit(this);
    m_find->setObjectName(QStringLiteral("findText"));
    m_find->setClearButtonEnabled(true);
    m_find->setMinimumWidth(160);
    findLabel->setBuddy(m_find);

    m_previous = new QToolButton(this);
    m_previous->setIcon(QIcon::fromTheme(QStringLiteral("go-up-search"), QIcon::fromTheme(QStringLiteral("go-previous"))));
    m_previous->setToolTip(i18n("Find Previous (Shift+F3)"));
    m_previous->setAutoRaise(true);
    if (m_previous->icon().isNull())
        m_previous->setArrowType(Qt::UpArrow);
    m_next = new QToolButton(this);
    m_next->setIcon(QIcon::fromTheme(QStringLiteral("go-down-search"), QIcon::fromTheme(QStringLiteral("go-next"))));
    m_next->setToolTip(i18n("Find Next (F3)"));
    m_next->setAutoRaise(true);
    if (m_next->icon().isNull())
        m_next->setArrowType(Qt::DownArrow);

    auto *replaceLabel = new QLabel(i18n("Replace &with:"), this);
    m_replace = new QLineEdit(this);
    m_replace->setObjectName(QStringLiteral("replaceText"));
    m_replace->setClearButtonEnabled(true);
    m_replace->setMinimumWidth(140);
    replaceLabel->setBuddy(m_replace);

    m_replaceOne = new QPushButton(i18n("&Replace"), this);
    m_replaceOne->setToolTip(i18n("Replace this match and find the next"));
    m_replaceAll = new QPushButton(i18n("Replace &All"), this);
    m_replaceAll->setToolTip(i18n("Replace every match in the document"));

    m_optionsButton = new QToolButton(this);
    m_optionsButton->setText(i18n("&Options"));
    m_optionsButton->setPopupMode(QToolButton::InstantPopup);
    m_optionsButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    auto *menu = new QMenu(m_optionsButton);
    QSettings settings;
    m_matchCase = menu->addAction(i18n("Match &case"));
    m_matchCase->setCheckable(true);
    m_matchCase->setChecked(settings.value(MatchCaseKey, false).toBool());
    m_wholeWords = menu->addAction(i18n("&Whole words only"));
    m_wholeWords->setCheckable(true);
    m_wholeWords->setChecked(settings.value(WholeWordsKey, false).toBool());
    m_regex = menu->addAction(i18n("&Regular expressions"));
    m_regex->setCheckable(true);
    m_regex->setChecked(settings.value(RegexKey, false).toBool());
    m_optionsButton->setMenu(menu);
    for (QAction *a : {m_matchCase, m_wholeWords, m_regex})
        connect(a, &QAction::toggled, this, [this] {
            saveOptions();
            setStatus(QString());
        });

    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("findStatus"));
    m_status->setMinimumWidth(QFontMetrics(m_status->font()).horizontalAdvance(QStringLiteral("Replaced 0000 matches")));

    auto *done = new QPushButton(i18n("&Done"), this);
    done->setToolTip(i18n("Close the Find & Replace bar (Esc)"));

    row->addWidget(findLabel);
    row->addWidget(m_find, 2);
    row->addWidget(m_previous);
    row->addWidget(m_next);
    row->addSpacing(8);
    row->addWidget(replaceLabel);
    row->addWidget(m_replace, 2);
    row->addWidget(m_replaceOne);
    row->addWidget(m_replaceAll);
    row->addWidget(m_optionsButton);
    row->addWidget(m_status, 1);
    row->addWidget(done);

    connect(m_previous, &QToolButton::clicked, this, &FindReplaceBar::findPrevious);
    connect(m_next, &QToolButton::clicked, this, &FindReplaceBar::findNext);
    connect(m_replaceOne, &QPushButton::clicked, this, &FindReplaceBar::replace);
    connect(m_replaceAll, &QPushButton::clicked, this, &FindReplaceBar::replaceAll);
    connect(done, &QPushButton::clicked, this, [this] {
        hide();
        Q_EMIT closed();
    });
    connect(m_find, &QLineEdit::textChanged, this, [this] {
        setStatus(QString());
        updateButtons();
    });
    m_find->installEventFilter(new EnterFilter(this, [this] { findNext(); }, [this] { findPrevious(); }));
    m_replace->installEventFilter(new EnterFilter(this, [this] { replace(); }, [this] { findPrevious(); }));

    auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, done, &QPushButton::click);

    updateButtons();
    hide();
}

void FindReplaceBar::setDocument(LokDocument *doc)
{
    if (m_doc)
        disconnect(m_doc, nullptr, this, nullptr);
    m_doc = doc;
    m_pending = Pending::None;
    setStatus(QString());
    if (doc) {
        connect(doc, &LokDocument::searchFound, this, &FindReplaceBar::onFound);
        connect(doc, &LokDocument::searchNotFound, this, &FindReplaceBar::onNotFound);
    }
}

void FindReplaceBar::prefill(const QString &selection)
{
    const QString text = selection.trimmed();
    if (!text.isEmpty() && text.size() <= 200 && !text.contains(QLatin1Char('\n')))
        m_find->setText(text);
    show();
}

void FindReplaceBar::showFind(const QString &selection)
{
    prefill(selection);
    m_find->setFocus();
    m_find->selectAll();
}

void FindReplaceBar::showReplace(const QString &selection)
{
    prefill(selection);
    if (m_find->text().isEmpty()) {
        m_find->setFocus();
    } else {
        m_replace->setFocus();
        m_replace->selectAll();
    }
}

QString FindReplaceBar::findText() const
{
    return m_find->text();
}

QString FindReplaceBar::statusText() const
{
    return m_status->text();
}

LokCommands::SearchOptions FindReplaceBar::options() const
{
    LokCommands::SearchOptions o;
    o.text = m_find->text();
    o.replacement = m_replace->text();
    o.matchCase = m_matchCase->isChecked();
    o.wholeWords = m_wholeWords->isChecked();
    o.regularExpression = m_regex->isChecked();
    return o;
}

void FindReplaceBar::setOptions(bool matchCase, bool wholeWords, bool regularExpression)
{
    m_matchCase->setChecked(matchCase);
    m_wholeWords->setChecked(wholeWords);
    m_regex->setChecked(regularExpression);
}

void FindReplaceBar::saveOptions() const
{
    QSettings settings;
    settings.setValue(MatchCaseKey, m_matchCase->isChecked());
    settings.setValue(WholeWordsKey, m_wholeWords->isChecked());
    settings.setValue(RegexKey, m_regex->isChecked());
}

void FindReplaceBar::updateButtons()
{
    const bool any = !m_find->text().isEmpty();
    m_previous->setEnabled(any);
    m_next->setEnabled(any);
    m_replaceOne->setEnabled(any);
    m_replaceAll->setEnabled(any);
}

void FindReplaceBar::setStatus(const QString &text, bool problem)
{
    m_status->setText(text);
    m_status->setStyleSheet(problem ? QStringLiteral("color: #c0392b; font-weight: bold;") : QString());
}

void FindReplaceBar::run(LokCommands::SearchCommand command, bool backward)
{
    if (!m_doc || m_find->text().isEmpty())
        return;
    LokCommands::SearchOptions o = options();
    o.backward = backward;
    m_pendingText = o.text;
    m_pending = command == LokCommands::SearchCommand::FindAll ? Pending::CountForReplaceAll : Pending::Find;
    setStatus(QString());
    LokCommands::search(m_doc, o, command);
}

void FindReplaceBar::findNext()
{
    if (!isVisible()) {
        showFind();
        if (m_find->text().isEmpty())
            return;
    }
    run(LokCommands::SearchCommand::Find);
}

void FindReplaceBar::findPrevious()
{
    if (!isVisible()) {
        showFind();
        if (m_find->text().isEmpty())
            return;
    }
    run(LokCommands::SearchCommand::Find, true);
}

void FindReplaceBar::replace()
{
    run(LokCommands::SearchCommand::Replace);
}

void FindReplaceBar::replaceAll()
{
    // LibreOffice doesn't report how many it replaced, so count the matches first.
    run(LokCommands::SearchCommand::FindAll);
}

void FindReplaceBar::onFound(const QString &text, int count, bool all)
{
    // Other searches (the outline's jumps, for one) also report here; only answer our own.
    if (m_pending == Pending::None || text != m_pendingText)
        return;
    if (m_pending == Pending::CountForReplaceAll && all) {
        m_pending = Pending::None;
        if (m_doc)
            LokCommands::search(m_doc, options(), LokCommands::SearchCommand::ReplaceAll);
        setStatus(count == 1 ? i18n("Replaced 1 match") : i18n("Replaced %1 matches", count));
        return;
    }
    m_pending = Pending::None;
    setStatus(QString());
}

void FindReplaceBar::onNotFound(const QString &text)
{
    if (m_pending == Pending::None || text != m_pendingText)
        return;
    m_pending = Pending::None;
    setStatus(i18n("Not found"), true);
}
