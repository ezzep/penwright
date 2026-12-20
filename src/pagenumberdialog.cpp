// SPDX-License-Identifier: GPL-3.0-or-later
#include "pagenumberdialog.h"
#include "i18n.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QPainter>
#include <QRadioButton>
#include <QSettings>
#include <QVBoxLayout>

/// Two small pages side by side, with the page number drawn where it will go.
class PageNumberPreview : public QWidget
{
public:
    using QWidget::QWidget;
    HeaderFooter::Area area = HeaderFooter::Area::Footer;
    Qt::Alignment alignment = Qt::AlignHCenter;
    HeaderFooter::NumberFormat format = HeaderFooter::NumberFormat::Number;
    bool skipFirst = false;

    QSize sizeHint() const override { return QSize(220, 150); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const int h = height() - 8;
        const int w = h * 85 / 110; // letter-shaped
        const int gap = 14;
        int x = (width() - (2 * w + gap)) / 2;
        for (int page = 1; page <= 2; ++page, x += w + gap) {
            const QRectF sheet(x + 0.5, 4.5, w, h);
            p.setPen(palette().color(QPalette::Mid));
            p.setBrush(Qt::white);
            p.drawRect(sheet);
            // Lines of text.
            const qreal margin = w * 0.14;
            p.setPen(QPen(QColor(0xb0, 0xb0, 0xb0), 2));
            for (qreal y = sheet.top() + h * 0.18; y < sheet.bottom() - h * 0.2; y += 6)
                p.drawLine(QPointF(sheet.left() + margin, y), QPointF(sheet.right() - margin, y));
            if (page == 1 && skipFirst)
                continue;
            QFont f = font();
            f.setPixelSize(qMax(7, h / 16));
            p.setFont(f);
            p.setPen(Qt::black);
            const qreal bandHeight = h * 0.12;
            const QRectF band(sheet.left() + margin, area == HeaderFooter::Area::Header ? sheet.top() + 2 : sheet.bottom() - bandHeight - 2,
                              w - 2 * margin, bandHeight);
            p.drawText(band, int(alignment | Qt::AlignVCenter), HeaderFooter::formatSample(format, page, 2));
        }
    }
};

PageNumberDialog::PageNumberDialog(QWidget *parent)
    : QDialog(parent)
    , m_area(new QComboBox)
    , m_left(new QRadioButton(i18n("&Left")))
    , m_center(new QRadioButton(i18n("&Center")))
    , m_right(new QRadioButton(i18n("&Right")))
    , m_format(new QComboBox)
    , m_skipFirst(new QCheckBox(i18n("Don't number the &first page (title page)")))
    , m_preview(new PageNumberPreview)
{
    setWindowTitle(i18n("Page Numbers"));
    m_area->setObjectName(QStringLiteral("area"));
    m_format->setObjectName(QStringLiteral("format"));
    m_skipFirst->setObjectName(QStringLiteral("skipFirst"));

    m_area->addItem(i18n("Bottom of page (footer)"), int(HeaderFooter::Area::Footer));
    m_area->addItem(i18n("Top of page (header)"), int(HeaderFooter::Area::Header));

    using F = HeaderFooter::NumberFormat;
    for (F format : {F::Number, F::PageNumber, F::PageOfTotal, F::NumberOfTotal, F::Dashes})
        m_format->addItem(HeaderFooter::formatSample(format, 1, 12), int(format));

    auto *alignRow = new QHBoxLayout;
    auto *alignGroup = new QButtonGroup(this);
    for (QRadioButton *b : {m_left, m_center, m_right}) {
        alignGroup->addButton(b);
        alignRow->addWidget(b);
    }
    alignRow->addStretch();

    auto *form = new QFormLayout;
    form->addRow(i18n("&Position:"), m_area);
    form->addRow(i18n("Alignment:"), alignRow);
    form->addRow(i18n("F&ormat:"), m_format);
    form->addRow(QString(), m_skipFirst);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(m_preview, 1);
    layout->addWidget(buttons);

    QSettings settings;
    settings.beginGroup(QStringLiteral("PageNumbers"));
    setArea(HeaderFooter::Area(settings.value(QStringLiteral("area"), int(HeaderFooter::Area::Footer)).toInt()));
    setAlignment(Qt::Alignment(settings.value(QStringLiteral("alignment"), int(Qt::AlignHCenter)).toInt()));
    setFormat(F(settings.value(QStringLiteral("format"), int(F::Number)).toInt()));

    connect(m_area, &QComboBox::currentIndexChanged, this, &PageNumberDialog::updatePreview);
    connect(m_format, &QComboBox::currentIndexChanged, this, &PageNumberDialog::updatePreview);
    connect(alignGroup, &QButtonGroup::buttonToggled, this, &PageNumberDialog::updatePreview);
    connect(m_skipFirst, &QCheckBox::toggled, this, &PageNumberDialog::updatePreview);
    updatePreview();
}

HeaderFooter::Area PageNumberDialog::area() const
{
    return HeaderFooter::Area(m_area->currentData().toInt());
}

Qt::Alignment PageNumberDialog::alignment() const
{
    if (m_left->isChecked())
        return Qt::AlignLeft;
    if (m_right->isChecked())
        return Qt::AlignRight;
    return Qt::AlignHCenter;
}

HeaderFooter::NumberFormat PageNumberDialog::format() const
{
    return HeaderFooter::NumberFormat(m_format->currentData().toInt());
}

bool PageNumberDialog::skipFirstPage() const
{
    return m_skipFirst->isChecked();
}

void PageNumberDialog::setArea(HeaderFooter::Area area)
{
    m_area->setCurrentIndex(qMax(0, m_area->findData(int(area))));
}

void PageNumberDialog::setAlignment(Qt::Alignment alignment)
{
    if (alignment & Qt::AlignLeft)
        m_left->setChecked(true);
    else if (alignment & Qt::AlignRight)
        m_right->setChecked(true);
    else
        m_center->setChecked(true);
}

void PageNumberDialog::setFormat(HeaderFooter::NumberFormat format)
{
    m_format->setCurrentIndex(qMax(0, m_format->findData(int(format))));
}

void PageNumberDialog::setSkipFirstPage(bool skip)
{
    m_skipFirst->setChecked(skip);
}

void PageNumberDialog::done(int result)
{
    if (result == QDialog::Accepted)
        remember();
    QDialog::done(result);
}

void PageNumberDialog::remember() const
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("PageNumbers"));
    settings.setValue(QStringLiteral("area"), int(area()));
    settings.setValue(QStringLiteral("alignment"), int(alignment()));
    settings.setValue(QStringLiteral("format"), int(format()));
}

void PageNumberDialog::updatePreview()
{
    m_preview->area = area();
    m_preview->alignment = alignment();
    m_preview->format = format();
    m_preview->skipFirst = skipFirstPage();
    m_preview->update();
}
