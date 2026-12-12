// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "thesaurus.h"

#include <QWidget>

class LokDocument;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;

/// The Thesaurus tab of the InfoBox: meanings and synonyms for the word at the cursor.
/// Double-click a synonym (or press Replace) to put it in place of the word.
class ThesaurusPanel : public QWidget
{
    Q_OBJECT
public:
    explicit ThesaurusPanel(QWidget *parent = nullptr);
    void setDocument(LokDocument *doc);

    /// Looks up the word at the cursor.
    void lookUpCursorWord();
    void lookUp(const QString &word);

private:
    void replaceWithCurrent();

    LokDocument *m_doc = nullptr;
    Thesaurus m_thesaurus;
    bool m_loaded = false;
    QLineEdit *m_word = nullptr;
    QTreeWidget *m_tree = nullptr;
    QPushButton *m_replace = nullptr;
    QLabel *m_note = nullptr;
};
