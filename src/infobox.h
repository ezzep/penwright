// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QPointer>
#include <QWidget>

class LokDocument;
class QAction;
class QComboBox;
class QRadioButton;
class QTabWidget;
class QToolButton;
class ThesaurusPanel;

/// The InfoBox: one tabbed panel for text, paragraph, page and table properties.
/// Every change applies to the document at once; there is no OK button.
class InfoBox : public QWidget
{
    Q_OBJECT
public:
    /// @p actions gives the window's shared actions by name (bold, align, bullets, ...),
    /// so buttons here and in menus and toolbars stay in step.
    InfoBox(const QHash<QString, QAction *> &actions, QWidget *parent = nullptr);

    void setDocument(LokDocument *doc);
    void showTableTab(bool show);
    /// Switches to the Thesaurus tab and looks up the word at the cursor.
    void showThesaurus();
    QSize sizeHint() const override { return QSize(300, 480); }

private:
    QWidget *buildTextTab();
    QWidget *buildParagraphTab();
    QWidget *buildPageTab();
    QWidget *buildTableTab();
    QToolButton *actionButton(const QString &name);
    QToolButton *colorButton(const QString &label, bool highlight);
    void onStateChanged(const QString &command, const QString &value);
    void refreshPage();
    void fillFonts();
    void fillStyles();

    QPointer<LokDocument> m_doc;
    const QHash<QString, QAction *> m_actions;
    QTabWidget *m_tabs;
    QWidget *m_tableTab = nullptr;
    ThesaurusPanel *m_thesaurus = nullptr;
    QComboBox *m_font = nullptr;
    QComboBox *m_size = nullptr;
    QComboBox *m_style = nullptr;
    QComboBox *m_spacing = nullptr;
    QComboBox *m_paper = nullptr;
    QComboBox *m_margins = nullptr;
    QRadioButton *m_portrait = nullptr;
    QRadioButton *m_landscape = nullptr;
    QToolButton *m_colorButton = nullptr;
    QToolButton *m_highlightButton = nullptr;
};
