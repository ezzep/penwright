// SPDX-License-Identifier: GPL-3.0-or-later
#include "notedialog.h"
#include "i18n.h"

#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QVBoxLayout>

NoteDialog::NoteDialog(QWidget *parent)
    : QDialog(parent)
    , m_footnote(new QRadioButton(i18n("&Footnote (bottom of the page)")))
    , m_endnote(new QRadioButton(i18n("&Endnote (end of the document)")))
    , m_automatic(new QRadioButton(i18n("&Automatic number")))
    , m_custom(new QRadioButton(i18n("&Custom mark:")))
    , m_mark(new QLineEdit)
{
    setWindowTitle(i18n("Footnote or Endnote"));
    m_footnote->setObjectName(QStringLiteral("footnote"));
    m_endnote->setObjectName(QStringLiteral("endnote"));
    m_automatic->setObjectName(QStringLiteral("automatic"));
    m_custom->setObjectName(QStringLiteral("custom"));
    m_mark->setObjectName(QStringLiteral("mark"));

    auto *kindBox = new QGroupBox(i18n("Insert"));
    auto *kindLayout = new QVBoxLayout(kindBox);
    kindLayout->addWidget(m_footnote);
    kindLayout->addWidget(m_endnote);
    auto *kinds = new QButtonGroup(this);
    kinds->addButton(m_footnote);
    kinds->addButton(m_endnote);

    auto *markBox = new QGroupBox(i18n("Numbering"));
    auto *markLayout = new QVBoxLayout(markBox);
    markLayout->addWidget(m_automatic);
    auto *customRow = new QHBoxLayout;
    customRow->addWidget(m_custom);
    m_mark->setMaxLength(8);
    m_mark->setPlaceholderText(i18n("such as * or †"));
    customRow->addWidget(m_mark, 1);
    markLayout->addLayout(customRow);
    auto *marks = new QButtonGroup(this);
    marks->addButton(m_automatic);
    marks->addButton(m_custom);
    m_automatic->setChecked(true);
    m_mark->setEnabled(false);
    connect(m_custom, &QRadioButton::toggled, m_mark, [this](bool on) {
        m_mark->setEnabled(on);
        if (on)
            m_mark->setFocus();
    });

    auto *hint = new QLabel(i18n("After you type the note, Back to Text (Page menu) returns to where you were."));
    hint->setWordWrap(true);
    hint->setForegroundRole(QPalette::PlaceholderText);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(i18n("&Insert"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    // A custom mark needs some text.
    const auto validate = [this, buttons] {
        buttons->button(QDialogButtonBox::Ok)->setEnabled(!m_custom->isChecked() || !m_mark->text().trimmed().isEmpty());
    };
    connect(m_custom, &QRadioButton::toggled, this, validate);
    connect(m_mark, &QLineEdit::textChanged, this, validate);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(kindBox);
    layout->addWidget(markBox);
    layout->addWidget(hint);
    layout->addWidget(buttons);

    const bool endnote = QSettings().value(QStringLiteral("Notes/kind")).toString() == QLatin1String("endnote");
    setKind(endnote ? Notes::Kind::Endnote : Notes::Kind::Footnote);
}

Notes::Kind NoteDialog::kind() const
{
    return m_endnote->isChecked() ? Notes::Kind::Endnote : Notes::Kind::Footnote;
}

QString NoteDialog::mark() const
{
    return m_custom->isChecked() ? m_mark->text().trimmed() : QString();
}

void NoteDialog::setKind(Notes::Kind kind)
{
    (kind == Notes::Kind::Endnote ? m_endnote : m_footnote)->setChecked(true);
}

void NoteDialog::setMark(const QString &mark)
{
    m_mark->setText(mark);
    (mark.trimmed().isEmpty() ? m_automatic : m_custom)->setChecked(true);
}

void NoteDialog::done(int result)
{
    if (result == QDialog::Accepted)
        QSettings().setValue(QStringLiteral("Notes/kind"), kind() == Notes::Kind::Endnote ? QStringLiteral("endnote") : QStringLiteral("footnote"));
    QDialog::done(result);
}
