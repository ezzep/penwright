// SPDX-License-Identifier: GPL-3.0-or-later
#include "convertdialog.h"
#include "convertrunner.h"
#include "i18n.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMimeData>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace
{
enum Column { StatusColumn, FileColumn, NoteColumn };

QString documentsDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
}

QString statusText(BatchConvert::Result result)
{
    switch (result) {
    case BatchConvert::Result::Converted:
        return i18n("Converted");
    case BatchConvert::Result::Skipped:
        return i18n("Skipped");
    case BatchConvert::Result::Failed:
        break;
    }
    return i18n("Failed");
}

QIcon statusIcon(BatchConvert::Result result)
{
    switch (result) {
    case BatchConvert::Result::Converted:
        return QIcon::fromTheme(QStringLiteral("dialog-ok-apply"));
    case BatchConvert::Result::Skipped:
        return QIcon::fromTheme(QStringLiteral("media-skip-forward"));
    case BatchConvert::Result::Failed:
        break;
    }
    return QIcon::fromTheme(QStringLiteral("dialog-error"));
}

}

ConvertDialog::ConvertDialog(QWidget *parent)
    : QDialog(parent)
    , m_runner(new ConvertRunner(this))
{
    setWindowTitle(i18n("Convert Word Pro Files"));
    setAcceptDrops(true);
    auto *layout = new QVBoxLayout(this);
    m_pages = new QStackedWidget(this);
    layout->addWidget(m_pages);

    // --- Setup page ---
    auto *setup = new QWidget(this);
    auto *setupLayout = new QVBoxLayout(setup);
    setupLayout->setContentsMargins(0, 0, 0, 0);
    auto *intro = new QLabel(i18n("Convert old Lotus Word Pro documents (.lwp) to a modern format in one go. "
                                  "Add folders (or drop them here) and Penwright finds every Word Pro file inside. "
                                  "Your original files are never changed."), setup);
    intro->setWordWrap(true);
    setupLayout->addWidget(intro);

    auto *inputRow = new QHBoxLayout;
    m_inputs = new QListWidget(setup);
    m_inputs->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_inputs->setMinimumHeight(110);
    inputRow->addWidget(m_inputs, 1);
    auto *inputButtons = new QVBoxLayout;
    auto *addFolder = new QPushButton(QIcon::fromTheme(QStringLiteral("folder-add")), i18n("Add &Folder…"), setup);
    auto *addFiles = new QPushButton(QIcon::fromTheme(QStringLiteral("document-open")), i18n("Add F&iles…"), setup);
    m_removeInput = new QPushButton(QIcon::fromTheme(QStringLiteral("list-remove")), i18n("&Remove"), setup);
    inputButtons->addWidget(addFolder);
    inputButtons->addWidget(addFiles);
    inputButtons->addWidget(m_removeInput);
    inputButtons->addStretch();
    inputRow->addLayout(inputButtons);
    setupLayout->addLayout(inputRow);
    m_recursive = new QCheckBox(i18n("Include &subfolders"), setup);
    setupLayout->addWidget(m_recursive);

    auto *form = new QFormLayout;
    m_format = new QComboBox(setup);
    m_format->addItem(i18n("OpenDocument Text (.odt), recommended for Penwright"), QStringLiteral("odt"));
    m_format->addItem(i18n("Microsoft Word (.docx), for sharing with Word users"), QStringLiteral("docx"));
    m_format->addItem(i18n("PDF (.pdf), for reading and printing only"), QStringLiteral("pdf"));
    m_format->addItem(i18n("Rich Text (.rtf)"), QStringLiteral("rtf"));
    form->addRow(i18n("Convert &to:"), m_format);

    auto *where = new QVBoxLayout;
    m_nextToOriginals = new QRadioButton(i18n("&Next to the originals"), setup);
    m_inFolder = new QRadioButton(i18n("In &one folder (keeps the subfolder layout):"), setup);
    auto *outputRow = new QHBoxLayout;
    m_outputDir = new QLineEdit(setup);
    m_outputDir->setPlaceholderText(i18n("Choose a folder"));
    m_browseOutput = new QPushButton(QIcon::fromTheme(QStringLiteral("document-open-folder")), i18n("&Browse…"), setup);
    outputRow->addSpacing(20);
    outputRow->addWidget(m_outputDir, 1);
    outputRow->addWidget(m_browseOutput);
    where->addWidget(m_nextToOriginals);
    where->addWidget(m_inFolder);
    where->addLayout(outputRow);
    form->addRow(i18n("Save converted files:"), where);
    setupLayout->addLayout(form);

    m_skipExisting = new QCheckBox(i18n("S&kip files that were already converted"), setup);
    m_skipExisting->setToolTip(i18n("Lets you stop a big batch and pick it up later. Turn off to convert everything again."));
    m_keepDates = new QCheckBox(i18n("Keep each document's original &date"), setup);
    m_keepDates->setToolTip(i18n("The converted file gets the old file's date, so your file manager still sorts them by when you wrote them."));
    setupLayout->addWidget(m_skipExisting);
    setupLayout->addWidget(m_keepDates);
    m_pages->addWidget(setup);

    // --- Progress page ---
    auto *progress = new QWidget(this);
    auto *progressLayout = new QVBoxLayout(progress);
    progressLayout->setContentsMargins(0, 0, 0, 0);
    m_status = new QLabel(progress);
    m_status->setWordWrap(true);
    m_progress = new QProgressBar(progress);
    m_results = new QTreeWidget(progress);
    m_results->setHeaderLabels({i18n("Status"), i18n("File"), i18n("Notes")});
    m_results->setRootIsDecorated(false);
    m_results->setUniformRowHeights(true);
    m_results->setAlternatingRowColors(true);
    m_results->header()->setSectionResizeMode(StatusColumn, QHeaderView::ResizeToContents);
    m_results->header()->setSectionResizeMode(FileColumn, QHeaderView::Interactive);
    m_results->header()->resizeSection(FileColumn, 300);
    m_results->header()->setStretchLastSection(true);
    m_results->setToolTip(i18n("Double-click a converted file to open it."));
    progressLayout->addWidget(m_status);
    progressLayout->addWidget(m_progress);
    progressLayout->addWidget(m_results, 1);
    m_pages->addWidget(progress);

    // --- Buttons ---
    m_buttons = new QDialogButtonBox(this);
    m_convertButton = m_buttons->addButton(i18n("&Convert"), QDialogButtonBox::AcceptRole);
    m_convertButton->setIcon(QIcon::fromTheme(QStringLiteral("document-save-as")));
    m_convertButton->setDefault(true);
    m_stopButton = m_buttons->addButton(i18n("&Stop"), QDialogButtonBox::ActionRole);
    m_stopButton->setIcon(QIcon::fromTheme(QStringLiteral("process-stop")));
    m_backButton = m_buttons->addButton(i18n("Convert &More…"), QDialogButtonBox::ActionRole);
    m_reportButton = m_buttons->addButton(i18n("Save &Report…"), QDialogButtonBox::ActionRole);
    m_openFolderButton = m_buttons->addButton(i18n("&Open Folder"), QDialogButtonBox::ActionRole);
    m_openFolderButton->setIcon(QIcon::fromTheme(QStringLiteral("document-open-folder")));
    m_buttons->addButton(QDialogButtonBox::Close);
    layout->addWidget(m_buttons);

    connect(addFolder, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, i18n("Add a Folder of Word Pro Files"), documentsDir());
        if (!dir.isEmpty())
            addPaths({dir});
    });
    connect(addFiles, &QPushButton::clicked, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(
            this, i18n("Add Word Pro Files"), documentsDir(),
            i18n("Lotus Word Pro (*.lwp *.mwp);;All documents (*.lwp *.mwp *.doc *.docx *.wpd *.rtf *.sxw *.wps);;All files (*)"));
        addPaths(files);
    });
    connect(m_removeInput, &QPushButton::clicked, this, [this] {
        qDeleteAll(m_inputs->selectedItems());
        updateButtons();
    });
    connect(m_inputs, &QListWidget::itemSelectionChanged, this, &ConvertDialog::updateButtons);
    connect(m_nextToOriginals, &QRadioButton::toggled, this, &ConvertDialog::updateButtons);
    connect(m_outputDir, &QLineEdit::textChanged, this, &ConvertDialog::updateButtons);
    connect(m_browseOutput, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, i18n("Save Converted Files In"),
                                                              m_outputDir->text().isEmpty() ? documentsDir() : m_outputDir->text());
        if (!dir.isEmpty()) {
            m_outputDir->setText(dir);
            m_inFolder->setChecked(true);
        }
    });
    connect(m_convertButton, &QPushButton::clicked, this, &ConvertDialog::startConversion);
    connect(m_stopButton, &QPushButton::clicked, m_runner, &ConvertRunner::cancel);
    connect(m_backButton, &QPushButton::clicked, this, &ConvertDialog::showSetup);
    connect(m_reportButton, &QPushButton::clicked, this, &ConvertDialog::saveReport);
    connect(m_openFolderButton, &QPushButton::clicked, this, &ConvertDialog::openOutputFolder);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_results, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item) {
        const int index = m_items.indexOf(item);
        if (index >= 0 && QFileInfo::exists(m_jobs.at(index).target))
            Q_EMIT openRequested(m_jobs.at(index).target);
    });
    connect(m_runner, &ConvertRunner::fileStarted, this, &ConvertDialog::onFileStarted);
    connect(m_runner, &ConvertRunner::fileFinished, this, &ConvertDialog::onFileFinished);
    connect(m_runner, &ConvertRunner::finished, this, &ConvertDialog::onFinished);

    loadSettings();
    resize(680, 480);
    showSetup();
}

ConvertDialog::~ConvertDialog() = default;

void ConvertDialog::addPaths(const QStringList &paths)
{
    for (const QString &path : paths) {
        const QString abs = QFileInfo(path).absoluteFilePath();
        if (abs.isEmpty() || !m_inputs->findItems(abs, Qt::MatchExactly).isEmpty())
            continue;
        auto *item = new QListWidgetItem(QIcon::fromTheme(QFileInfo(abs).isDir() ? QStringLiteral("folder")
                                                                                  : QStringLiteral("application-vnd.lotus-wordpro"),
                                                          QIcon::fromTheme(QStringLiteral("text-x-generic"))),
                                         abs, m_inputs);
        item->setToolTip(abs);
    }
    updateButtons();
}

BatchConvert::Options ConvertDialog::options() const
{
    BatchConvert::Options o;
    o.format = m_format->currentData().toString();
    o.outputDir = m_inFolder->isChecked() ? m_outputDir->text().trimmed() : QString();
    o.recursive = m_recursive->isChecked();
    o.overwrite = !m_skipExisting->isChecked();
    o.keepDates = m_keepDates->isChecked();
    return o;
}

void ConvertDialog::loadSettings()
{
    QSettings s;
    s.beginGroup(QStringLiteral("BatchConvert"));
    const int format = m_format->findData(s.value(QStringLiteral("format"), QStringLiteral("odt")).toString());
    m_format->setCurrentIndex(std::max(0, format));
    m_recursive->setChecked(s.value(QStringLiteral("recursive"), true).toBool());
    m_outputDir->setText(s.value(QStringLiteral("outputDir")).toString());
    (s.value(QStringLiteral("useOutputDir"), false).toBool() ? m_inFolder : m_nextToOriginals)->setChecked(true);
    m_skipExisting->setChecked(s.value(QStringLiteral("skipExisting"), true).toBool());
    m_keepDates->setChecked(s.value(QStringLiteral("keepDates"), true).toBool());
}

void ConvertDialog::saveSettings() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("BatchConvert"));
    s.setValue(QStringLiteral("format"), m_format->currentData());
    s.setValue(QStringLiteral("recursive"), m_recursive->isChecked());
    s.setValue(QStringLiteral("outputDir"), m_outputDir->text());
    s.setValue(QStringLiteral("useOutputDir"), m_inFolder->isChecked());
    s.setValue(QStringLiteral("skipExisting"), m_skipExisting->isChecked());
    s.setValue(QStringLiteral("keepDates"), m_keepDates->isChecked());
}

void ConvertDialog::updateButtons()
{
    const bool onSetup = m_pages->currentIndex() == 0;
    const bool running = m_runner->isRunning();
    m_removeInput->setEnabled(!m_inputs->selectedItems().isEmpty());
    m_outputDir->setEnabled(m_inFolder->isChecked());
    m_convertButton->setVisible(onSetup);
    m_convertButton->setEnabled(m_inputs->count() > 0 && (!m_inFolder->isChecked() || !m_outputDir->text().trimmed().isEmpty()));
    m_stopButton->setVisible(!onSetup && running);
    m_backButton->setVisible(!onSetup && !running);
    m_reportButton->setVisible(!onSetup && !running);
    m_openFolderButton->setVisible(!onSetup && !running && m_counts[int(BatchConvert::Result::Converted)] > 0);
}

void ConvertDialog::showSetup()
{
    m_pages->setCurrentIndex(0);
    updateButtons();
}

bool ConvertDialog::startConversion()
{
    const BatchConvert::Options opts = options();
    QStringList inputs;
    for (int i = 0; i < m_inputs->count(); ++i)
        inputs << m_inputs->item(i)->text();
    const BatchConvert::Plan plan = BatchConvert::plan(inputs, opts);
    if (plan.jobs.isEmpty()) {
        QMessageBox::information(this, windowTitle(),
                                 plan.missing.isEmpty() ? i18n("No Word Pro files (.lwp) were found in the chosen folders.")
                                                        : i18n("These could not be found:\n%1", plan.missing.join(QLatin1Char('\n'))));
        return false;
    }
    saveSettings();

    m_jobs = plan.jobs;
    m_items.clear();
    m_results->clear();
    m_counts[0] = m_counts[1] = m_counts[2] = 0;
    m_done = 0;
    // Show each file relative to the folder all of them share, so "Sermons/1998/list.lwp"
    // and "Letters/list.lwp" can be told apart.
    QString common = QFileInfo(m_jobs.first().source).absolutePath();
    for (const BatchConvert::Job &job : std::as_const(m_jobs)) {
        while (!(QFileInfo(job.source).absolutePath() + QLatin1Char('/')).startsWith(common + QLatin1Char('/')) && common.size() > 1)
            common = QFileInfo(common).absolutePath();
    }
    for (const BatchConvert::Job &job : std::as_const(m_jobs)) {
        auto *item = new QTreeWidgetItem(m_results);
        item->setText(StatusColumn, i18n("Waiting"));
        item->setText(FileColumn, QDir(common).relativeFilePath(job.source));
        item->setToolTip(FileColumn, job.source);
        m_items << item;
    }
    m_progress->setRange(0, m_jobs.size());
    m_progress->setValue(0);
    m_status->setText(i18n("Starting the conversion engine…"));
    m_pages->setCurrentIndex(1);
    m_runner->start(m_jobs, opts);
    updateButtons();
    return true;
}

void ConvertDialog::onFileStarted(int index)
{
    m_status->setText(i18n("Converting %1 of %2: %3", QString::number(index + 1), QString::number(m_jobs.size()), QFileInfo(m_jobs.at(index).source).fileName()));
    m_items.at(index)->setText(StatusColumn, i18n("Working…"));
    m_results->scrollToItem(m_items.at(index));
}

void ConvertDialog::onFileFinished(int index, BatchConvert::Result result, const QString &message)
{
    QTreeWidgetItem *item = m_items.at(index);
    item->setText(StatusColumn, statusText(result));
    item->setIcon(StatusColumn, statusIcon(result));
    const QString target = m_jobs.at(index).target;
    item->setText(NoteColumn, result == BatchConvert::Result::Converted ? i18n("Saved as %1", QFileInfo(target).fileName()) : message);
    item->setToolTip(NoteColumn, result == BatchConvert::Result::Converted ? target : message);
    ++m_counts[int(result)];
    m_progress->setValue(++m_done);
}

void ConvertDialog::onFinished(bool cancelled)
{
    const int converted = m_counts[int(BatchConvert::Result::Converted)];
    const int skipped = m_counts[int(BatchConvert::Result::Skipped)];
    const int failed = m_counts[int(BatchConvert::Result::Failed)];
    QString text = i18n("%1 converted, %2 skipped, %3 failed.", QString::number(converted), QString::number(skipped), QString::number(failed));
    if (cancelled)
        text = i18n("Stopped. %1 files were not converted.", int(m_jobs.size()) - m_done) + QLatin1Char(' ') + text;
    else
        text = i18n("Finished.") + QLatin1Char(' ') + text;
    if (failed)
        text += QLatin1Char(' ') + i18n("The notes say why each failed file couldn't be converted.");
    if (cancelled) {
        for (int i = 0; i < m_items.size(); ++i) {
            if (m_items.at(i)->icon(StatusColumn).isNull())
                m_items.at(i)->setText(StatusColumn, i18n("Not converted"));
        }
    }
    m_status->setText(text);
    updateButtons();
    Q_EMIT conversionFinished();
}

void ConvertDialog::saveReport()
{
    const QString path = QFileDialog::getSaveFileName(this, i18n("Save Conversion Report"),
                                                      documentsDir() + QStringLiteral("/word-pro-conversion.csv"),
                                                      i18n("Spreadsheet (CSV) (*.csv)"));
    if (path.isEmpty())
        return;
    QStringList lines;
    lines << BatchConvert::csvLine({i18n("Result"), i18n("Original"), i18n("Converted file"), i18n("Notes")});
    for (int i = 0; i < m_jobs.size(); ++i) {
        const QTreeWidgetItem *item = m_items.at(i);
        const bool converted = QFileInfo::exists(m_jobs.at(i).target);
        lines << BatchConvert::csvLine({item->text(StatusColumn), m_jobs.at(i).source, converted ? m_jobs.at(i).target : QString(),
                                        item->text(NoteColumn)});
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QMessageBox::warning(this, windowTitle(), i18n("Could not save %1.", path));
        return;
    }
    f.write((lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
}

void ConvertDialog::openOutputFolder()
{
    QString dir = options().outputDir;
    if (dir.isEmpty()) {
        for (const BatchConvert::Job &job : std::as_const(m_jobs)) {
            if (QFileInfo::exists(job.target)) {
                dir = QFileInfo(job.target).absolutePath();
                break;
            }
        }
    }
    if (!dir.isEmpty())
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

void ConvertDialog::reject()
{
    // Close button, Esc and the window's X all end up here.
    if (m_runner->isRunning()) {
        const auto answer = QMessageBox::question(this, windowTitle(), i18n("Stop converting? Files already converted are kept."),
                                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes)
            return;
        m_runner->cancel();
    }
    saveSettings();
    QDialog::reject();
}

void ConvertDialog::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls() && m_pages->currentIndex() == 0)
        event->acceptProposedAction();
}

void ConvertDialog::dropEvent(QDropEvent *event)
{
    QStringList paths;
    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.isLocalFile())
            paths << url.toLocalFile();
    }
    addPaths(paths);
    event->acceptProposedAction();
}
