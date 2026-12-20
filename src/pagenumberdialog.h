// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "headerfooter.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QRadioButton;
class PageNumberPreview;

/// Page > Page Numbers: where page numbers go, how they're aligned and how they read,
/// with a small picture of the page. Remembers the last choices.
class PageNumberDialog : public QDialog
{
    Q_OBJECT
public:
    explicit PageNumberDialog(QWidget *parent = nullptr);

    HeaderFooter::Area area() const;
    Qt::Alignment alignment() const;
    HeaderFooter::NumberFormat format() const;
    /// "Don't number the first page": page 1 becomes a title page with no header or footer.
    bool skipFirstPage() const;

    void setArea(HeaderFooter::Area area);
    void setAlignment(Qt::Alignment alignment);
    void setFormat(HeaderFooter::NumberFormat format);
    void setSkipFirstPage(bool skip);

    /// Saves the choices for next time (done on OK).
    void remember() const;
    void done(int result) override;

private:
    void updatePreview();

    QComboBox *m_area;
    QRadioButton *m_left;
    QRadioButton *m_center;
    QRadioButton *m_right;
    QComboBox *m_format;
    QCheckBox *m_skipFirst;
    PageNumberPreview *m_preview;
};
