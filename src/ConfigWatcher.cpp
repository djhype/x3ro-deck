// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ConfigWatcher.h"

#include "Config.h"

#include <QFile>
#include <QFileInfo>

ConfigWatcher::ConfigWatcher(QObject *parent)
    : QObject(parent)
{
    // Editors save in bursts (write, rename, touch the directory).
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(150);
    connect(&m_debounce, &QTimer::timeout, this, &ConfigWatcher::check);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
}

QByteArray ConfigWatcher::read()
{
    QFile file(Config::configPath());
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QByteArray bytes = file.readAll();
    return bytes.isNull() ? QByteArray("") : bytes;
}

void ConfigWatcher::start()
{
    watch();
    check(); // edited since it was loaded
}

void ConfigWatcher::watch()
{
    // The folder too: an editor that replaces the file leaves its watch on the
    // old one. For a linked file (dotfiles) also the folder it really lives in.
    const QFileInfo file(Config::configPath());
    for (const QString &path : {file.filePath(), file.path(), QFileInfo(file.canonicalFilePath()).path()}) {
        if (!path.isEmpty() && QFileInfo::exists(path) && !m_watcher.files().contains(path) && !m_watcher.directories().contains(path)) {
            m_watcher.addPath(path);
        }
    }
}

void ConfigWatcher::check()
{
    watch();
    const QByteArray now = read();
    if (now != m_seen || now.isNull() != m_seen.isNull()) {
        Q_EMIT changed();
    }
}
