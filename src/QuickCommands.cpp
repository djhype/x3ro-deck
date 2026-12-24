// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

#include "QuickCommands.h"

#include "Config.h"
#include "Paths.h"

#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QSettings>
#include <QTimer>

#include <algorithm>

namespace
{
constexpr int kDebounceMs = 150;

QString settingsKey(const QString &checkout, const QString &list)
{
    return QStringLiteral("quick/%1/%2").arg(checkout, list);
}
} // namespace

QuickCommands::QuickCommands(QObject *parent)
    : QObject(parent)
    , m_watcher(new QFileSystemWatcher(this))
    , m_debounce(new QTimer(this))
{
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(kDebounceMs);
    auto touched = [this](const QString &path) {
        for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it) {
            if (Paths::same(path, it->dir) || Paths::same(QFileInfo(path).absolutePath(), it->dir)) {
                m_pending.insert(it.key());
            }
        }
        m_debounce->start();
    };
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, touched);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, touched);
    connect(m_debounce, &QTimer::timeout, this, [this] {
        const QSet<QString> pending = std::exchange(m_pending, {});
        for (const QString &key : pending) {
            rescan(key);
        }
    });
}

void QuickCommands::watch(const QString &key, const QString &name, const QString &dir)
{
    unwatch(key);
    m_entries.insert(key, {name, dir, CommandDetector::detectAll(dir)});
    watchFiles(dir);
}

void QuickCommands::unwatch(const QString &key)
{
    const auto it = m_entries.constFind(key);
    if (it == m_entries.cend()) {
        return;
    }
    const QString dir = it->dir;
    m_entries.erase(it);
    m_pending.remove(key);
    if (std::any_of(m_entries.cbegin(), m_entries.cend(), [&dir](const Entry &e) { return Paths::same(e.dir, dir); })) {
        return; // another checkout of the same folder
    }
    QStringList paths = m_watcher->files() + m_watcher->directories();
    paths.removeIf([&dir](const QString &p) { return !Paths::same(p, dir) && !Paths::same(QFileInfo(p).absolutePath(), dir); });
    // A checkout inside this one watches its own folder.
    paths.removeIf([this](const QString &p) {
        return std::any_of(m_entries.cbegin(), m_entries.cend(), [&p](const Entry &e) { return Paths::same(e.dir, p); });
    });
    if (!paths.isEmpty()) {
        m_watcher->removePaths(paths);
    }
}

void QuickCommands::rename(const QHash<QString, QString> &nameByKey)
{
    // Every old value is read and removed before a new one is written, since
    // one checkout's new name may be another's old one.
    QSettings settings;
    QHash<QString, QVariant> moved;
    for (auto it = nameByKey.cbegin(); it != nameByKey.cend(); ++it) {
        const auto entry = m_entries.find(it.key());
        if (entry == m_entries.end() || entry->name == it.value()) {
            continue;
        }
        for (const QString &list : {QStringLiteral("pinned"), QStringLiteral("hidden")}) {
            moved.insert(settingsKey(it.value(), list), settings.value(settingsKey(entry->name, list)));
        }
    }
    for (auto it = nameByKey.cbegin(); it != nameByKey.cend(); ++it) {
        const auto entry = m_entries.find(it.key());
        if (entry == m_entries.end() || entry->name == it.value()) {
            continue;
        }
        settings.remove(settingsKey(entry->name, QStringLiteral("pinned")));
        settings.remove(settingsKey(entry->name, QStringLiteral("hidden")));
        entry->name = it.value();
    }
    for (auto it = moved.cbegin(); it != moved.cend(); ++it) {
        if (it->isValid()) {
            settings.setValue(it.key(), *it);
        } else {
            settings.remove(it.key()); // left by an earlier checkout of this name
        }
    }
}

void QuickCommands::watchFiles(const QString &dir)
{
    if (!QFileInfo(dir).isDir()) {
        return;
    }
    // The folder catches files that appear, and editors that save by
    // replacing the file, which drops it from the watcher.
    QStringList paths{dir};
    for (const QString &name : CommandDetector::watchedFiles()) {
        const QString path = QDir(dir).filePath(name);
        if (QFileInfo::exists(path)) {
            paths.append(path);
        }
    }
    const QStringList current = m_watcher->files() + m_watcher->directories();
    paths.removeIf([&](const QString &p) { return current.contains(p); });
    if (!paths.isEmpty()) {
        m_watcher->addPaths(paths);
    }
}

void QuickCommands::rescan(const QString &checkout)
{
    const auto it = m_entries.find(checkout);
    if (it == m_entries.end()) {
        return;
    }
    watchFiles(it->dir);
    QList<DetectedCommand> next = CommandDetector::detectAll(it->dir);
    const auto same = [](const DetectedCommand &a, const DetectedCommand &b) {
        return a.label == b.label && a.command == b.command && a.group == b.group && a.source == b.source && a.description == b.description;
    };
    if (std::equal(next.begin(), next.end(), it->detected.begin(), it->detected.end(), same)) {
        return;
    }
    it->detected = std::move(next);
    Q_EMIT changed(checkout);
}

const QList<DetectedCommand> &QuickCommands::detected(const QString &checkout) const
{
    static const QList<DetectedCommand> none;
    const auto it = m_entries.constFind(checkout);
    return it != m_entries.cend() ? it->detected : none;
}

QStringList QuickCommands::flags(const QString &checkout, const QString &list) const
{
    const auto it = m_entries.constFind(checkout);
    return it != m_entries.cend() ? QSettings().value(settingsKey(it->name, list)).toStringList() : QStringList();
}

void QuickCommands::setFlag(const QString &checkout, const QString &list, const QString &key, bool on)
{
    const auto it = m_entries.constFind(checkout);
    if (it == m_entries.cend()) {
        return;
    }
    QStringList keys = flags(checkout, list);
    if (on == keys.contains(key)) {
        return;
    }
    if (on) {
        keys.append(key);
    } else {
        keys.removeAll(key);
    }
    QSettings settings;
    if (keys.isEmpty()) {
        settings.remove(settingsKey(it->name, list));
    } else {
        settings.setValue(settingsKey(it->name, list), keys);
    }
    Q_EMIT changed(checkout);
}

void QuickCommands::setPinned(const QString &checkout, const QString &key, bool on)
{
    setFlag(checkout, QStringLiteral("pinned"), key, on);
}

void QuickCommands::setHidden(const QString &checkout, const QString &key, bool on)
{
    setFlag(checkout, QStringLiteral("hidden"), key, on);
}

QList<QuickEntry> QuickCommands::entries(const QString &checkout, const QList<QuickCommand> &manual) const
{
    const QStringList pinned = flags(checkout, QStringLiteral("pinned"));
    const QStringList hidden = flags(checkout, QStringLiteral("hidden"));
    QList<QuickEntry> out;
    auto add = [&](const QString &label, const QString &command, const QString &group, const QString &source,
                   const QString &description = QString()) {
        QuickEntry e;
        e.key = source + QLatin1Char(':') + label;
        e.label = label;
        e.command = command;
        e.group = group;
        e.source = source;
        e.description = description;
        e.pinned = pinned.contains(e.key);
        e.hidden = hidden.contains(e.key);
        out.append(e);
    };
    for (const QuickCommand &q : manual) {
        add(q.label, q.command, q.group, manualSource());
    }
    for (const DetectedCommand &d : detected(checkout)) {
        add(d.label, d.command, d.group, d.source, d.description);
    }
    std::stable_partition(out.begin(), out.end(), [](const QuickEntry &e) { return e.pinned; });
    return out;
}
