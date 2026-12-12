// SPDX-License-Identifier: GPL-3.0-or-later
#include "thesauruspanel.h"
#include "i18n.h"
#include "lokcommands.h"
#include "lokdocument.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace
{
QString partOfSpeechName(const QString &pos)
{
    if (pos == QLatin1String("noun"))
        return i18n("Noun");
    if (pos == QLatin1String("verb"))
        return i18n("Verb");
    if (pos == QLatin1String("adj"))
        return i18n("Adjective");
    if (pos == QLatin1String("adv"))
        return i18n("Adverb");
    return pos;
}
}

ThesaurusPanel::ThesaurusPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    auto *row = new QHBoxLayout;
    m_word = new QLineEdit(this);
    m_word->setPlaceholderText(i18n("Word to look up"));
    m_word->setClearButtonEnabled(true);
    auto *fromCursor = new QToolButton(this);
    fromCursor->setIcon(QIcon::fromTheme(QStringLiteral("edit-select-text")));
    fromCursor->setToolTip(i18n("Look up the word at the cursor"));
    row->addWidget(m_word, 1);
    row->addWidget(fromCursor);
    layout->addLayout(row);

    m_tree = new QTreeWidget(this);
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);
    layout->addWidget(m_tree, 1);

    m_replace = new QPushButton(QIcon::fromTheme(QStringLiteral("edit-find-replace")), i18n("&Replace"), this);
    m_replace->setEnabled(false);
    layout->addWidget(m_replace);
    m_note = new QLabel(this);
    m_note->setWordWrap(true);
    m_note->hide();
    layout->addWidget(m_note);

    connect(m_word, &QLineEdit::returnPressed, this, [this] { lookUp(m_word->text()); });
    connect(fromCursor, &QToolButton::clicked, this, &ThesaurusPanel::lookUpCursorWord);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
        m_replace->setEnabled(m_doc && item && item->parent());
    });
    connect(m_tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) {
        if (item && item->parent())
            replaceWithCurrent();
    });
    connect(m_replace, &QPushButton::clicked, this, &ThesaurusPanel::replaceWithCurrent);
}

void ThesaurusPanel::setDocument(LokDocument *doc)
{
    m_doc = doc;
    m_replace->setEnabled(false);
}

void ThesaurusPanel::lookUpCursorWord()
{
    if (!m_doc)
        return;
    QPointer<ThesaurusPanel> self(this);
    LokCommands::wordAtCursor(m_doc, [self](const QString &word) {
        if (self && !word.isEmpty())
            self->lookUp(word);
    });
}

void ThesaurusPanel::lookUp(const QString &word)
{
    if (!m_loaded) {
        m_loaded = true;
        m_thesaurus.open();
    }
    m_word->setText(word);
    m_tree->clear();
    if (!m_thesaurus.isOpen()) {
        m_note->setText(i18n("No thesaurus found. Install the \"mythes-en\" package."));
        m_note->show();
        return;
    }
    const auto meanings = m_thesaurus.lookup(word);
    if (meanings.isEmpty()) {
        m_note->setText(i18n("No synonyms for \"%1\".", word));
        m_note->show();
        return;
    }
    m_note->hide();
    for (const auto &meaning : meanings) {
        auto *top = new QTreeWidgetItem(m_tree);
        top->setText(0, partOfSpeechName(meaning.partOfSpeech) + QStringLiteral(": ") + meaning.synonyms.first());
        top->setFlags(Qt::ItemIsEnabled);
        for (const QString &syn : meaning.synonyms)
            new QTreeWidgetItem(top, {syn});
    }
    m_tree->expandAll();
}

void ThesaurusPanel::replaceWithCurrent()
{
    QTreeWidgetItem *item = m_tree->currentItem();
    if (!m_doc || !item || !item->parent())
        return;
    LokCommands::replaceWordAtCursor(m_doc, item->text(0));
    lookUp(item->text(0));
}
