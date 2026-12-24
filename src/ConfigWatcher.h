// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArray>
#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>

// Notices edits of config.json made outside the app. What the app wrote or
// loaded itself is marked as seen and not reported.
class ConfigWatcher : public QObject
{
    Q_OBJECT
public:
    explicit ConfigWatcher(QObject *parent = nullptr);

    void start();
    // The file's bytes; null when it is missing.
    static QByteArray read();
    const QByteArray &seen() const { return m_seen; }
    void markSeen(const QByteArray &bytes) { m_seen = bytes; }

Q_SIGNALS:
    void changed();

private:
    void watch();
    void check();

    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QByteArray m_seen;
};
