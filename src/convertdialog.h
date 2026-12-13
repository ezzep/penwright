// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "batchconvert.h"

#include <QDialog>

class ConvertRunner;
class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;

/// File > Convert Word Pro Files: pick folders of old documents, convert them all.
class ConvertDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ConvertDialog(QWidget *parent = nullptr);
    ~ConvertDialog() override;

    void addPaths(const QStringList &paths);
    /// For tests: the runner, so its child program can be swapped.
    ConvertRunner *runner() const { return m_runner; }

    /// Starts converting with the current choices. Returns false if there is nothing to do.
    bool startConversion();

Q_SIGNALS:
    /// The user double-clicked a converted file.
    void openRequested(const QString &path);
    void conversionFinished();

public Q_SLOTS:
    void reject() override;

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    BatchConvert::Options options() const;
    void loadSettings();
    void saveSettings() const;
    void updateButtons();
    void onFileStarted(int index);
    void onFileFinished(int index, BatchConvert::Result result, const QString &message);
    void onFinished(bool cancelled);
    void saveReport();
    void openOutputFolder();
    void showSetup();

    QStackedWidget *m_pages = nullptr;
    // Setup page
    QListWidget *m_inputs = nullptr;
    QPushButton *m_removeInput = nullptr;
    QCheckBox *m_recursive = nullptr;
    QComboBox *m_format = nullptr;
    QRadioButton *m_nextToOriginals = nullptr;
    QRadioButton *m_inFolder = nullptr;
    QLineEdit *m_outputDir = nullptr;
    QPushButton *m_browseOutput = nullptr;
    QCheckBox *m_skipExisting = nullptr;
    QCheckBox *m_keepDates = nullptr;
    // Progress page
    QLabel *m_status = nullptr;
    QProgressBar *m_progress = nullptr;
    QTreeWidget *m_results = nullptr;

    QPushButton *m_convertButton = nullptr;
    QPushButton *m_stopButton = nullptr;
    QPushButton *m_backButton = nullptr;
    QPushButton *m_reportButton = nullptr;
    QPushButton *m_openFolderButton = nullptr;
    QDialogButtonBox *m_buttons = nullptr;

    ConvertRunner *m_runner = nullptr;
    QVector<BatchConvert::Job> m_jobs;
    QVector<QTreeWidgetItem *> m_items;
    int m_counts[3] = {0, 0, 0};
    int m_done = 0;
};
