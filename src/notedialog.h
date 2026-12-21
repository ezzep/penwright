// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "notes.h"

#include <QDialog>

class QLineEdit;
class QRadioButton;

/// Insert > Footnote/Endnote: which kind of note, and whether it is numbered automatically
/// or gets a mark of the user's own (such as * or †). Remembers the kind for next time.
class NoteDialog : public QDialog
{
    Q_OBJECT
public:
    explicit NoteDialog(QWidget *parent = nullptr);

    Notes::Kind kind() const;
    /// The custom mark, or empty for automatic numbering.
    QString mark() const;

    void setKind(Notes::Kind kind);
    void setMark(const QString &mark);

    void done(int result) override;

private:
    QRadioButton *m_footnote;
    QRadioButton *m_endnote;
    QRadioButton *m_automatic;
    QRadioButton *m_custom;
    QLineEdit *m_mark;
};
