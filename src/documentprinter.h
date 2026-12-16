// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QSizeF>
#include <QString>
#include <QTemporaryDir>
#include <QVector>
#include <memory>

class LokDocument;
class QPrinter;
namespace Poppler
{
class Document;
}

/// Prints a document exactly as "Export as PDF" lays it out: the engine writes a PDF of the
/// document to a temporary folder and its pages are drawn onto the printer as vector graphics.
/// Print Preview draws the same pages, so what the preview shows is what comes out.
class DocumentPrinter
{
public:
    DocumentPrinter();
    ~DocumentPrinter();

    /// Exports @p doc. Returns false (with @p error) if the engine could not write it.
    bool prepare(LokDocument *doc, QString *error = nullptr);
    /// Loads an existing PDF instead (tests).
    bool load(const QString &pdfPath, QString *error = nullptr);

    int pageCount() const;
    /// Page size in points (1/72 inch).
    QSizeF pageSize(int index) const;

    /// Sets the printer's paper to the document's first page and draws on the whole sheet,
    /// so the document's own margins are kept.
    void setUpPrinter(QPrinter *printer) const;
    /// The 0-based pages @p printer asks for: all, a range, or @p currentPage (1-based).
    QVector<int> pagesToPrint(const QPrinter *printer, int currentPage) const;
    /// Draws the pages onto @p printer (Print Preview, and printing to a file).
    /// Text is drawn as outlines. Returns false if nothing could be drawn.
    bool print(QPrinter *printer, int currentPage) const;

    /// Arguments for CUPS's `lp` that print the engine's PDF itself on @p printer, with the
    /// copies, duplex, color, paper and pages chosen in the print dialog. The PDF keeps its
    /// real fonts, so this is what a printer gets. Empty if @p printer isn't a CUPS printer.
    QStringList lpArguments(const QPrinter *printer, int currentPage) const;
    /// What lpArguments() reads from the printer.
    struct Choices {
        QString printer;
        QString title;
        int copies = 1;
        bool collate = true;
        int sides = 0; ///< 0 one-sided, 1 long edge, 2 short edge
        bool grayscale = false;
        QString media; ///< "Letter", "A4", ... or empty
        bool fitToPage = false; ///< the paper differs from the document's page size
        QVector<int> pages; ///< 0-based
    };
    static QStringList lpArguments(const Choices &choices, int pageCount, const QString &pdfPath);
    /// Sends the PDF to the printer with `lp`. Returns false (with @p error) if that failed
    /// or `lp` isn't installed; @p usedLp tells which.
    bool sendToPrinter(const QPrinter *printer, int currentPage, bool *usedLp, QString *error = nullptr) const;
    QString pdfPath() const { return m_path; }

private:
    QTemporaryDir m_dir;
    QString m_path;
    std::unique_ptr<Poppler::Document> m_pdf;
};
