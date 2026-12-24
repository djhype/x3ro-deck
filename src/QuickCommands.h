// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "CommandDetector.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QStringList>

class QFileSystemWatcher;
class QTimer;
struct QuickCommand;

// One quick command as the Docker panel shows it.
struct QuickEntry
{
    QString key; // "<source>:<label>", stable across scans
    QString label;
    QString command;
    QString group;
    QString source; // "Manual" for config.json's quickCommands
    QString description;
    bool pinned = false;
    bool hidden = false;
};

// Detected quick commands per checkout, re-scanned when their files change,
// plus the user's pinned and hidden entries (QSettings, per checkout name).
class QuickCommands : public QObject
{
    Q_OBJECT
public:
    explicit QuickCommands(QObject *parent = nullptr);

    // Checkouts are addressed by a key that stays when they are renamed; the
    // name only says where their flags are stored. Scans the folder and
    // watches its files; watching a key again moves it to the new folder.
    void watch(const QString &key, const QString &name, const QString &dir);
    void unwatch(const QString &key);
    // Renames checkouts, all at once so names can swap, with their flags.
    void rename(const QHash<QString, QString> &nameByKey);
    void rescan(const QString &checkout);
    const QList<DetectedCommand> &detected(const QString &checkout) const;

    // Manual commands first, then detected ones by source; pinned entries
    // move to the front, keeping that order among themselves.
    QList<QuickEntry> entries(const QString &checkout, const QList<QuickCommand> &manual) const;
    void setPinned(const QString &checkout, const QString &key, bool on);
    void setHidden(const QString &checkout, const QString &key, bool on);

    static QString manualSource() { return QStringLiteral("Manual"); }

Q_SIGNALS:
    void changed(const QString &checkout);

private:
    struct Entry
    {
        QString name;
        QString dir;
        QList<DetectedCommand> detected;
    };
    void watchFiles(const QString &dir);
    void setFlag(const QString &checkout, const QString &list, const QString &key, bool on);
    QStringList flags(const QString &checkout, const QString &list) const;

    QHash<QString, Entry> m_entries;
    QFileSystemWatcher *m_watcher;
    QTimer *m_debounce;
    QSet<QString> m_pending;
};
