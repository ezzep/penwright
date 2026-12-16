// SPDX-License-Identifier: GPL-3.0-or-later
#include "documentprinter.h"
#include "i18n.h"
#include "lokdocument.h"

#include <poppler-qt6.h>

#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPrinter>
#include <QProcess>
#include <QStandardPaths>

DocumentPrinter::DocumentPrinter() = default;
DocumentPrinter::~DocumentPrinter() = default;

bool DocumentPrinter::prepare(LokDocument *doc, QString *error)
{
    if (!doc) {
        if (error)
            *error = i18n("There is no document to print.");
        return false;
    }
    if (!m_dir.isValid()) {
        if (error)
            *error = i18n("Could not make a temporary folder.");
        return false;
    }
    const QString path = m_dir.filePath(QStringLiteral("print.pdf"));
    QString saveError;
    if (!doc->saveAs(path, QStringLiteral("pdf"), false, &saveError)) {
        if (error)
            *error = saveError.isEmpty() ? i18n("The engine could not lay out the document for printing.") : saveError;
        return false;
    }
    return load(path, error);
}

bool DocumentPrinter::load(const QString &pdfPath, QString *error)
{
    m_path = pdfPath;
    m_pdf = Poppler::Document::load(pdfPath);
    if (!m_pdf || m_pdf->isLocked() || m_pdf->numPages() < 1) {
        m_pdf.reset();
        if (error)
            *error = i18n("Could not read the printable copy of the document.");
        return false;
    }
    // Vector drawing: text stays sharp at any printer resolution, and the preview stays small.
    m_pdf->setRenderBackend(Poppler::Document::QPainterBackend);
    m_pdf->setRenderHint(Poppler::Document::Antialiasing);
    m_pdf->setRenderHint(Poppler::Document::TextAntialiasing);
    return true;
}

int DocumentPrinter::pageCount() const
{
    return m_pdf ? m_pdf->numPages() : 0;
}

QSizeF DocumentPrinter::pageSize(int index) const
{
    if (!m_pdf)
        return {};
    const std::unique_ptr<Poppler::Page> page = m_pdf->page(index);
    return page ? page->pageSizeF() : QSizeF();
}

void DocumentPrinter::setUpPrinter(QPrinter *printer) const
{
    printer->setFullPage(true);
    printer->setDocName(printer->docName().isEmpty() ? i18n("Document") : printer->docName());
    const QSizeF size = pageSize(0);
    if (size.isEmpty())
        return;
    const bool landscape = size.width() > size.height();
    const QSizeF portrait = landscape ? size.transposed() : size;
    // QPageSize matches Letter, A4 and the other standard sizes within a point or two.
    printer->setPageLayout(QPageLayout(QPageSize(portrait, QPageSize::Point, QString(), QPageSize::FuzzyMatch),
                                       landscape ? QPageLayout::Landscape : QPageLayout::Portrait, QMarginsF()));
    printer->setFromTo(1, pageCount());
}

QVector<int> DocumentPrinter::pagesToPrint(const QPrinter *printer, int currentPage) const
{
    const int count = pageCount();
    QVector<int> pages;
    switch (printer->printRange()) {
    case QPrinter::PageRange: {
        const int from = qBound(1, printer->fromPage() > 0 ? printer->fromPage() : 1, count);
        const int to = qBound(from, printer->toPage() > 0 ? printer->toPage() : count, count);
        for (int i = from; i <= to; ++i)
            pages << i - 1;
        break;
    }
    case QPrinter::CurrentPage:
        pages << qBound(1, currentPage, count) - 1;
        break;
    default:
        for (int i = 0; i < count; ++i)
            pages << i;
        break;
    }
    if (count == 0)
        pages.clear();
    return pages;
}

bool DocumentPrinter::print(QPrinter *printer, int currentPage) const
{
    const QVector<int> pages = pagesToPrint(printer, currentPage);
    if (pages.isEmpty())
        return false;
    QPainter painter;
    if (!painter.begin(printer))
        return false;
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const double dpi = printer->resolution();
    bool first = true;
    for (const int index : pages) {
        const std::unique_ptr<Poppler::Page> page = m_pdf->page(index);
        if (!page)
            continue;
        if (!first)
            printer->newPage();
        first = false;
        // Fit the document page onto the sheet (they are the same size unless the
        // paper was changed in the print dialog), centred.
        const QRectF sheet = printer->paperRect(QPrinter::DevicePixel);
        const QSizeF pagePx = page->pageSizeF() * (dpi / 72.0);
        const double scale = std::min(sheet.width() / pagePx.width(), sheet.height() / pagePx.height());
        painter.save();
        painter.translate((sheet.width() - pagePx.width() * scale) / 2.0, (sheet.height() - pagePx.height() * scale) / 2.0);
        painter.scale(scale, scale);
        painter.setClipRect(QRectF(QPointF(0, 0), pagePx));
        page->renderToPainter(&painter, dpi, dpi);
        painter.restore();
    }
    return painter.end();
}

QStringList DocumentPrinter::lpArguments(const QPrinter *printer, int currentPage) const
{
    if (printer->outputFormat() != QPrinter::NativeFormat || printer->printerName().isEmpty() || m_path.isEmpty())
        return {};
    Choices c;
    c.printer = printer->printerName();
    c.title = printer->docName();
    c.copies = qMax(1, printer->copyCount());
    c.collate = printer->collateCopies();
    const bool landscape = printer->pageLayout().orientation() == QPageLayout::Landscape;
    switch (printer->duplex()) {
    case QPrinter::DuplexLongSide:
        c.sides = 1;
        break;
    case QPrinter::DuplexShortSide:
        c.sides = 2;
        break;
    case QPrinter::DuplexAuto:
        c.sides = landscape ? 2 : 1;
        break;
    case QPrinter::DuplexNone:
        c.sides = 0;
        break;
    }
    c.grayscale = printer->colorMode() == QPrinter::GrayScale;
    if (printer->pageLayout().pageSize().id() != QPageSize::Custom)
        c.media = printer->pageLayout().pageSize().key();
    const QSizeF paper = printer->pageLayout().pageSize().size(QPageSize::Point);
    const QSizeF page = pageSize(0);
    const QSizeF upright = page.width() > page.height() ? page.transposed() : page;
    c.fitToPage = qAbs(paper.width() - upright.width()) > 3 || qAbs(paper.height() - upright.height()) > 3;
    c.pages = pagesToPrint(printer, currentPage);
    return lpArguments(c, pageCount(), m_path);
}

QStringList DocumentPrinter::lpArguments(const Choices &c, int pageCount, const QString &pdfPath)
{
    if (c.printer.isEmpty() || c.pages.isEmpty() || pdfPath.isEmpty())
        return {};
    QStringList args{QStringLiteral("-d"), c.printer};
    if (!c.title.isEmpty())
        args << QStringLiteral("-t") << c.title;
    if (c.copies > 1) {
        args << QStringLiteral("-n") << QString::number(c.copies);
        args << QStringLiteral("-o") << (c.collate ? QStringLiteral("collate=true") : QStringLiteral("collate=false"));
    }
    static const char *const sides[] = {"sides=one-sided", "sides=two-sided-long-edge", "sides=two-sided-short-edge"};
    args << QStringLiteral("-o") << QString::fromLatin1(sides[qBound(0, c.sides, 2)]);
    if (c.grayscale)
        args << QStringLiteral("-o") << QStringLiteral("print-color-mode=monochrome");
    if (!c.media.isEmpty())
        args << QStringLiteral("-o") << QStringLiteral("media=") + c.media;
    // Scale only when the paper chosen differs from the document's page, so a Letter
    // document on Letter paper prints at exactly 100%.
    if (c.fitToPage)
        args << QStringLiteral("-o") << QStringLiteral("fit-to-page");
    if (c.pages.size() != pageCount) {
        // pagesToPrint() gives one page or a contiguous run.
        const QString range = c.pages.size() == 1 ? QString::number(c.pages.first() + 1)
                                                  : QStringLiteral("%1-%2").arg(c.pages.first() + 1).arg(c.pages.last() + 1);
        args << QStringLiteral("-P") << range;
    }
    args << QStringLiteral("--") << pdfPath;
    return args;
}

bool DocumentPrinter::sendToPrinter(const QPrinter *printer, int currentPage, bool *usedLp, QString *error) const
{
    if (usedLp)
        *usedLp = false;
    const QStringList args = lpArguments(printer, currentPage);
    const QString lp = QStandardPaths::findExecutable(QStringLiteral("lp"));
    if (args.isEmpty() || lp.isEmpty()) {
        if (error)
            *error = lp.isEmpty() ? i18n("The lp command (CUPS) is not installed.") : i18n("No printer was chosen.");
        return false;
    }
    if (usedLp)
        *usedLp = true;
    QProcess process;
    process.start(lp, args);
    if (!process.waitForFinished(60000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        if (error) {
            const QString detail = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
            *error = detail.isEmpty() ? i18n("The printing system did not accept the document.") : detail;
        }
        return false;
    }
    return true;
}
