// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <LibreOfficeKit/LibreOfficeKit.hxx>

#include "writingtools.h"

#include <QString>
#include <memory>

/// Owns the single LibreOfficeKit instance for the process.
/// LibreOffice can only be started once per process, so every document shares it.
class LokEngine
{
public:
    static LokEngine &instance();

    /// Starts LibreOffice on first use. Returns false and fills @p error if it can't.
    bool start(QString *error = nullptr);
    bool isStarted() const { return m_office != nullptr; }
    lok::Office *office() const { return m_office.get(); }

    /// Spelling and grammar settings to write into the profile at start().
    /// Defaults to WritingTools::loadSettings(); call before start() to override.
    void setWritingSettings(const WritingTools::Settings &settings);
    WritingTools::Settings writingSettings() const { return m_writing; }
    /// Penwright's private LibreOffice profile folder.
    static QString profileDir();

    /// The LibreOffice program directory in use (PENWRIGHT_LO_PATH overrides it).
    static QString programDir();
    /// LibreOffice version string, e.g. "24.2.7.2".
    QString version() const;

    /// Shuts LibreOffice down. Call after every document is closed.
    void shutdown();

private:
    LokEngine() = default;
    std::unique_ptr<lok::Office> m_office;
    WritingTools::Settings m_writing;
    bool m_writingSet = false;
    QString m_lastError;
};
