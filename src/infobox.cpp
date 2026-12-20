// SPDX-License-Identifier: GPL-3.0-or-later
#include "infobox.h"
#include "thesauruspanel.h"
#include "i18n.h"
#include "lokcommands.h"
#include "lokdocument.h"

#include <QAction>
#include <QButtonGroup>
#include <QColorDialog>
#include <QComboBox>
#include <QCompleter>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{
const QStringList StandardSizes = {QStringLiteral("8"), QStringLiteral("9"), QStringLiteral("10"), QStringLiteral("10.5"),
                                   QStringLiteral("11"), QStringLiteral("12"), QStringLiteral("14"), QStringLiteral("16"),
                                   QStringLiteral("18"), QStringLiteral("20"), QStringLiteral("24"), QStringLiteral("28"),
                                   QStringLiteral("32"), QStringLiteral("36"), QStringLiteral("48"), QStringLiteral("72")};

struct MarginPreset {
    const char *label;
    int mm100;
};
const MarginPreset MarginPresets[] = {
    {"Normal (1 in)", 2540},
    {"Moderate (0.75 in)", 1905},
    {"Narrow (0.5 in)", 1270},
    {"Wide (1.25 in)", 3175},
    {"2 cm", 2000},
};

QIcon swatch(const QColor &color, bool highlight)
{
    QPixmap pm(16, 16);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    if (highlight) {
        p.fillRect(QRect(1, 1, 14, 14), color.isValid() ? color : QColor(Qt::transparent));
        p.setPen(Qt::gray);
        p.drawRect(QRect(1, 1, 13, 13));
    } else {
        p.setPen(Qt::black);
        QFont f = p.font();
        f.setBold(true);
        f.setPixelSize(11);
        p.setFont(f);
        p.drawText(QRect(0, 0, 16, 12), Qt::AlignCenter, QStringLiteral("A"));
        p.fillRect(QRect(1, 12, 14, 3), color.isValid() ? color : QColor(Qt::black));
    }
    return QIcon(pm);
}

QGroupBox *group(const QString &title, QLayout *layout)
{
    auto *box = new QGroupBox(title);
    box->setFlat(true);
    box->setLayout(layout);
    return box;
}
}

InfoBox::InfoBox(const QHash<QString, QAction *> &actions, QWidget *parent)
    : QWidget(parent)
    , m_actions(actions)
    , m_tabs(new QTabWidget(this))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(m_tabs);
    m_tabs->setDocumentMode(true);
    m_tabs->addTab(buildTextTab(), i18n("Text"));
    m_tabs->addTab(buildParagraphTab(), i18n("Paragraph"));
    m_tabs->addTab(buildPageTab(), i18n("Page"));
    m_thesaurus = new ThesaurusPanel(this);
    m_tabs->addTab(m_thesaurus, i18n("Thesaurus"));
    m_tableTab = buildTableTab();
    m_tabs->setTabToolTip(0, i18n("Font, size, attributes and color"));
    m_tabs->setTabToolTip(1, i18n("Style, alignment, spacing, indents and lists"));
    m_tabs->setTabToolTip(2, i18n("Paper size, orientation and margins"));
    m_tabs->setTabToolTip(3, i18n("Synonyms for the word at the cursor"));
    setEnabled(false);
}

QToolButton *InfoBox::actionButton(const QString &name)
{
    auto *button = new QToolButton;
    button->setAutoRaise(true);
    if (QAction *a = m_actions.value(name)) {
        button->setDefaultAction(a);
        if (a->icon().isNull())
            button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    }
    return button;
}

QToolButton *InfoBox::colorButton(const QString &label, bool highlight)
{
    auto *button = new QToolButton;
    button->setText(label);
    button->setToolTip(label);
    button->setIcon(swatch(QColor(), highlight));
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setPopupMode(QToolButton::InstantPopup);
    button->setAutoRaise(true);

    auto *menu = new QMenu(button);
    const auto apply = [this, highlight](const QColor &c) {
        if (highlight)
            LokCommands::setHighlight(m_doc, c);
        else
            LokCommands::setTextColor(m_doc, c);
    };
    menu->addAction(highlight ? i18n("No Highlight") : i18n("Automatic"), this, [apply] { apply(QColor()); });
    menu->addSeparator();
    const QList<QPair<QString, QColor>> colors = highlight
        ? QList<QPair<QString, QColor>>{{i18n("Yellow"), QColor(QRgb(0xFFFF00))}, {i18n("Green"), QColor(QRgb(0x00FF00))},
                                        {i18n("Light Blue"), QColor(QRgb(0x00FFFF))}, {i18n("Pink"), QColor(QRgb(0xFF00FF))},
                                        {i18n("Light Gray"), QColor(QRgb(0xD9D9D9))}}
        : QList<QPair<QString, QColor>>{{i18n("Black"), QColor(QRgb(0x000000))}, {i18n("Dark Red"), QColor(QRgb(0x8B0000))},
                                        {i18n("Red"), QColor(QRgb(0xC9211E))}, {i18n("Dark Blue"), QColor(QRgb(0x1C3D8C))},
                                        {i18n("Blue"), QColor(QRgb(0x2A6099))}, {i18n("Green"), QColor(QRgb(0x2E7D32))},
                                        {i18n("Gray"), QColor(QRgb(0x666666))}};
    for (const auto &[name, color] : colors) {
        const QColor c = color;
        menu->addAction(swatch(c, true), name, this, [apply, c] { apply(c); });
    }
    menu->addSeparator();
    menu->addAction(i18n("More Colors…"), this, [this, apply, label] {
        const QColor c = QColorDialog::getColor(Qt::black, this, label);
        if (c.isValid())
            apply(c);
    });
    button->setMenu(menu);
    return button;
}

QWidget *InfoBox::buildTextTab()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);

    auto *form = new QFormLayout;
    m_font = new QComboBox;
    m_font->setEditable(true);
    m_font->setInsertPolicy(QComboBox::NoInsert);
    m_font->completer()->setCompletionMode(QCompleter::PopupCompletion);
    m_font->completer()->setFilterMode(Qt::MatchContains);
    m_font->setMinimumContentsLength(14);
    m_size = new QComboBox;
    m_size->setEditable(true);
    m_size->setInsertPolicy(QComboBox::NoInsert);
    m_size->addItems(StandardSizes);
    form->addRow(i18n("Font:"), m_font);
    form->addRow(i18n("Size:"), m_size);
    v->addLayout(form);

    connect(m_font, &QComboBox::textActivated, this, [this](const QString &f) { LokCommands::setFont(m_doc, f); });
    connect(m_size, &QComboBox::textActivated, this, [this](const QString &s) {
        bool ok = false;
        const double pt = QString(s).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
        if (ok)
            LokCommands::setFontSize(m_doc, pt);
    });

    auto *attrs = new QHBoxLayout;
    for (const char *name : {"format_bold", "format_italic", "format_underline", "format_strikeout",
                             "format_superscript", "format_subscript"})
        attrs->addWidget(actionButton(QString::fromLatin1(name)));
    attrs->addStretch();
    v->addWidget(group(i18n("Attributes"), attrs));

    auto *colors = new QHBoxLayout;
    m_colorButton = colorButton(i18n("Text Color"), false);
    m_highlightButton = colorButton(i18n("Highlight"), true);
    colors->addWidget(m_colorButton);
    colors->addWidget(m_highlightButton);
    colors->addStretch();
    v->addWidget(group(i18n("Color"), colors));
    v->addStretch();
    return page;
}

QWidget *InfoBox::buildParagraphTab()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);

    auto *form = new QFormLayout;
    m_style = new QComboBox;
    m_style->setEditable(true);
    m_style->setInsertPolicy(QComboBox::NoInsert);
    m_style->completer()->setFilterMode(Qt::MatchContains);
    m_style->setMinimumContentsLength(14);
    form->addRow(i18n("Style:"), m_style);
    connect(m_style, &QComboBox::textActivated, this, [this](const QString &s) { LokCommands::setParagraphStyle(m_doc, s); });

    m_spacing = new QComboBox;
    m_spacing->addItem(i18n("Single"), QByteArray(".uno:SpacePara1"));
    m_spacing->addItem(i18n("1.5 Lines"), QByteArray(".uno:SpacePara15"));
    m_spacing->addItem(i18n("Double"), QByteArray(".uno:SpacePara2"));
    form->addRow(i18n("Line spacing:"), m_spacing);
    connect(m_spacing, &QComboBox::activated, this, [this](int i) {
        if (m_doc)
            m_doc->uno(m_spacing->itemData(i).toByteArray());
    });
    v->addLayout(form);

    auto *align = new QHBoxLayout;
    for (const char *name : {"format_align_left", "format_align_center", "format_align_right", "format_align_justify"})
        align->addWidget(actionButton(QString::fromLatin1(name)));
    align->addStretch();
    v->addWidget(group(i18n("Alignment"), align));

    auto *grid = new QGridLayout;
    grid->addWidget(new QLabel(i18n("Indent:")), 0, 0);
    grid->addWidget(actionButton(QStringLiteral("format_indent_less")), 0, 1);
    grid->addWidget(actionButton(QStringLiteral("format_indent_more")), 0, 2);
    grid->addWidget(new QLabel(i18n("Space between paragraphs:")), 1, 0);
    grid->addWidget(actionButton(QStringLiteral("format_space_less")), 1, 1);
    grid->addWidget(actionButton(QStringLiteral("format_space_more")), 1, 2);
    grid->setColumnStretch(3, 1);
    v->addWidget(group(i18n("Indents and Spacing"), grid));

    auto *lists = new QHBoxLayout;
    lists->addWidget(actionButton(QStringLiteral("format_bullets")));
    lists->addWidget(actionButton(QStringLiteral("format_numbering")));
    lists->addStretch();
    v->addWidget(group(i18n("Lists"), lists));
    v->addStretch();
    return page;
}

QWidget *InfoBox::buildPageTab()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    auto *form = new QFormLayout;

    m_paper = new QComboBox;
    for (const auto &paper : LokCommands::paperSizes())
        m_paper->addItem(paper.name, paper.mm100);
    m_paper->addItem(i18n("Other"), QSize());
    form->addRow(i18n("Paper:"), m_paper);

    auto *orient = new QHBoxLayout;
    m_portrait = new QRadioButton(i18n("Portrait"));
    m_landscape = new QRadioButton(i18n("Landscape"));
    auto *orientGroup = new QButtonGroup(page);
    orientGroup->addButton(m_portrait);
    orientGroup->addButton(m_landscape);
    orient->addWidget(m_portrait);
    orient->addWidget(m_landscape);
    orient->addStretch();
    form->addRow(i18n("Orientation:"), orient);

    m_margins = new QComboBox;
    for (const auto &preset : MarginPresets)
        m_margins->addItem(i18n(preset.label), preset.mm100);
    m_margins->setCurrentIndex(-1);
    m_margins->setPlaceholderText(i18n("Choose…"));
    form->addRow(i18n("Margins:"), m_margins);
    v->addLayout(form);

    // Headers, footers and page numbers share the Page menu's actions, so they stay in step.
    auto *headerFooter = new QVBoxLayout;
    auto *toggles = new QHBoxLayout;
    toggles->addWidget(actionButton(QStringLiteral("page_header")));
    toggles->addWidget(actionButton(QStringLiteral("page_footer")));
    toggles->addStretch();
    headerFooter->addLayout(toggles);
    headerFooter->addWidget(actionButton(QStringLiteral("page_first_different")));
    QToolButton *numbers = actionButton(QStringLiteral("page_numbers"));
    numbers->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    headerFooter->addWidget(numbers);
    v->addWidget(group(i18n("Header && Footer"), headerFooter));
    v->addStretch();

    const auto applySize = [this] {
        QSize size = m_paper->currentData().toSize();
        if (size.isEmpty() || !m_doc)
            return;
        if (m_landscape->isChecked())
            size.transpose();
        LokCommands::setPageSize(m_doc, size);
    };
    connect(m_paper, &QComboBox::activated, this, applySize);
    connect(m_portrait, &QRadioButton::clicked, this, [this] {
        // Orientation flips whatever size the page has now, even an unlisted one.
        if (!m_doc)
            return;
        const QVector<QRect> pages = m_doc->pageRects();
        if (pages.isEmpty())
            return;
        QSize twips = pages.first().size();
        if (twips.width() > twips.height())
            LokCommands::setPageSize(m_doc, QSize(twips.height(), twips.width()) * 2540 / 1440);
    });
    connect(m_landscape, &QRadioButton::clicked, this, [this] {
        if (!m_doc)
            return;
        const QVector<QRect> pages = m_doc->pageRects();
        if (pages.isEmpty())
            return;
        QSize twips = pages.first().size();
        if (twips.width() < twips.height())
            LokCommands::setPageSize(m_doc, QSize(twips.height(), twips.width()) * 2540 / 1440);
    });
    connect(m_margins, &QComboBox::activated, this, [this](int i) {
        LokCommands::setMargins(m_doc, m_margins->itemData(i).toInt());
    });
    return page;
}

QWidget *InfoBox::buildTableTab()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    auto *rows = new QVBoxLayout;
    for (const char *name : {"table_insert_row_above", "table_insert_row_below", "table_delete_rows"}) {
        QToolButton *b = actionButton(QString::fromLatin1(name));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        rows->addWidget(b);
    }
    v->addWidget(group(i18n("Rows"), rows));
    auto *cols = new QVBoxLayout;
    for (const char *name : {"table_insert_column_left", "table_insert_column_right", "table_delete_columns"}) {
        QToolButton *b = actionButton(QString::fromLatin1(name));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        cols->addWidget(b);
    }
    v->addWidget(group(i18n("Columns"), cols));
    auto *table = new QVBoxLayout;
    for (const char *name : {"table_merge_cells", "table_delete"}) {
        QToolButton *b = actionButton(QString::fromLatin1(name));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        table->addWidget(b);
    }
    v->addWidget(group(i18n("Table"), table));
    v->addStretch();
    return page;
}

void InfoBox::showTableTab(bool show)
{
    const int index = m_tabs->indexOf(m_tableTab);
    if (show && index < 0) {
        m_tabs->addTab(m_tableTab, i18n("Table"));
        m_tabs->setCurrentWidget(m_tableTab); // the InfoBox follows the selection
    } else if (!show && index >= 0) {
        const bool wasCurrent = m_tabs->currentWidget() == m_tableTab;
        m_tabs->removeTab(index);
        if (wasCurrent)
            m_tabs->setCurrentIndex(0);
    }
}

void InfoBox::showThesaurus()
{
    m_tabs->setCurrentWidget(m_thesaurus);
    m_thesaurus->lookUpCursorWord();
}

void InfoBox::setDocument(LokDocument *doc)
{
    if (m_doc)
        disconnect(m_doc, nullptr, this, nullptr);
    m_doc = doc;
    m_thesaurus->setDocument(doc);
    setEnabled(doc != nullptr);
    showTableTab(false);
    if (!doc)
        return;
    connect(doc, &LokDocument::stateChanged, this, &InfoBox::onStateChanged);
    connect(doc, &LokDocument::sizeChanged, this, &InfoBox::refreshPage);
    fillFonts();
    fillStyles();
    refreshPage();
    for (const char *cmd : {".uno:CharFontName", ".uno:FontHeight", ".uno:StyleApply", ".uno:Color", ".uno:CharBackColor"})
        onStateChanged(QString::fromLatin1(cmd), doc->state(QString::fromLatin1(cmd)));
}

void InfoBox::fillFonts()
{
    const QSignalBlocker block(m_font);
    const QString current = m_font->currentText();
    m_font->clear();
    m_font->addItems(LokCommands::fontNames(m_doc));
    m_font->setEditText(current);
}

void InfoBox::fillStyles()
{
    const QSignalBlocker block(m_style);
    const QString current = m_style->currentText();
    m_style->clear();
    m_style->addItems(LokCommands::paragraphStyles(m_doc));
    m_style->setEditText(current);
}

void InfoBox::refreshPage()
{
    if (!m_doc)
        return;
    const QVector<QRect> pages = m_doc->pageRects();
    if (pages.isEmpty())
        return;
    // Page under the cursor, from "Page 2 of 5".
    int index = 0;
    const QString pageState = m_doc->state(QStringLiteral(".uno:StatePageNumber"));
    static const QRegularExpression firstNumber(QStringLiteral("(\\d+)"));
    const auto m = firstNumber.match(pageState);
    if (m.hasMatch())
        index = qBound(0, m.captured(1).toInt() - 1, int(pages.size()) - 1);
    const QSize twips = pages.at(index).size();
    const bool landscape = twips.width() > twips.height();
    {
        const QSignalBlocker b1(m_portrait), b2(m_landscape);
        m_portrait->setChecked(!landscape);
        m_landscape->setChecked(landscape);
    }
    const QSize portraitMm100 = (landscape ? twips.transposed() : twips) * 2540 / 1440;
    const QSignalBlocker b(m_paper);
    int found = m_paper->count() - 1; // "Other"
    for (int i = 0; i < m_paper->count() - 1; ++i) {
        const QSize s = m_paper->itemData(i).toSize();
        if (qAbs(s.width() - portraitMm100.width()) < 60 && qAbs(s.height() - portraitMm100.height()) < 60) {
            found = i;
            break;
        }
    }
    m_paper->setCurrentIndex(found);
}

void InfoBox::onStateChanged(const QString &command, const QString &value)
{
    if (command == QLatin1String(".uno:CharFontName")) {
        const QSignalBlocker b(m_font);
        m_font->setEditText(value);
    } else if (command == QLatin1String(".uno:FontHeight")) {
        const QSignalBlocker b(m_size);
        m_size->setEditText(value == QLatin1String("0") ? QString() : value);
    } else if (command == QLatin1String(".uno:StyleApply")) {
        const QSignalBlocker b(m_style);
        if (m_style->findText(value) < 0 && !value.isEmpty())
            fillStyles(); // a style we haven't listed yet, e.g. one just created
        m_style->setEditText(value);
    } else if (command == QLatin1String(".uno:Color")) {
        m_colorButton->setIcon(swatch(LokCommands::colorFromState(value), false));
    } else if (command == QLatin1String(".uno:CharBackColor")) {
        m_highlightButton->setIcon(swatch(LokCommands::colorFromState(value), true));
    } else if (command.startsWith(QLatin1String(".uno:SpacePara")) && value == QLatin1String("true")) {
        const QSignalBlocker b(m_spacing);
        const int i = m_spacing->findData(command.toLatin1());
        if (i >= 0)
            m_spacing->setCurrentIndex(i);
    } else if (command == QLatin1String(".uno:StatePageNumber")) {
        refreshPage();
    }
}
