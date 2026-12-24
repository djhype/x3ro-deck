// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

#include "TmuxManager.h"

#include "Config.h"
#include "Paths.h"
#include "SessionShell.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryFile>

namespace
{
const char *kEnvOption = "@x3ro-deck-env";
const char *kShellOption = "@x3ro-deck-shell";
// Set while our bindings keep the mouse from copying: the bindings they
// replaced, base64, so turning copying back on restores them as they were.
const char *kNoCopyOption = "@x3ro-deck-no-copy-on-select";
const char *kDefaultConfig = R"(# x3ro-deck tmux server (tmux -L x3ro-deck). x3ro-deck writes this file
# only when it is missing, so edits here are kept.
set -g status off
set -g mouse on
set -g history-limit 100000
set -sg escape-time 0
set -g focus-events on
set -s extended-keys on
set -g allow-passthrough on
set -g set-clipboard on
set -g default-terminal "tmux-256color"
set -as terminal-features ",xterm-256color:RGB:clipboard:usstyle"
setw -g aggressive-resize on
set -g prefix C-a
unbind C-b
bind C-a send-prefix
)";
} // namespace

TmuxManager::TmuxManager(QObject *parent)
    : SessionBackend(parent)
    , m_configPath(Config::configDir() + QStringLiteral("/tmux.conf"))
{
    // Agent terminals run `tmux attach`, which refuses to nest inside another
    // tmux client; x3ro-deck may itself be launched from a tmux pane.
    qunsetenv("TMUX");
    qunsetenv("TMUX_PANE");
    QFile conf(m_configPath);
    if (!conf.exists()) {
        QDir().mkpath(Config::configDir());
        if (conf.open(QIODevice::WriteOnly)) {
            conf.write(kDefaultConfig);
        }
    }
    connect(&m_poll, &QTimer::timeout, this, &TmuxManager::poll);
}

QStringList TmuxManager::baseArgs() const
{
    return {QStringLiteral("-L"), socketName(), QStringLiteral("-f"), m_configPath};
}

bool TmuxManager::hasSession(const QString &name) const
{
    QProcess has;
    has.start(QStringLiteral("tmux"), baseArgs() << QStringLiteral("has-session") << QStringLiteral("-t") << (QLatin1Char('=') + name));
    has.waitForFinished(2000);
    return has.exitStatus() == QProcess::NormalExit && has.exitCode() == 0;
}

bool TmuxManager::createSession(const QString &name, const QString &dir, const QString &startCommand, const Environment &env,
                                const QStringList &shell)
{
    const SessionShell sh = SessionShell::resolve(shell);
    QStringList args = baseArgs();
    if (sh.login) {
        // tmux starts default-shell as a login shell, which on a PTY reads the
        // rc files. It is read when the pane spawns, so it is set in the same
        // call, after the config file, and kept for panes split by hand.
        args << QStringLiteral("set-option") << QStringLiteral("-g") << QStringLiteral("default-shell") << sh.program
             << QStringLiteral(";");
    }
    args << QStringLiteral("new-session") << QStringLiteral("-d") << QStringLiteral("-s") << name << QStringLiteral("-c") << dir
         << QStringLiteral("-x") << QStringLiteral("200") << QStringLiteral("-y") << QStringLiteral("50");
    QJsonObject tag;
    for (auto it = env.cbegin(); it != env.cend(); ++it) {
        args << QStringLiteral("-e") << it.key() + QLatin1Char('=') + it.value();
        tag.insert(it.key(), it.value());
    }
    if (!sh.login) {
        // Several arguments: tmux runs them directly, not through default-shell.
        args << sh.program << sh.argv.mid(1);
    }
    QProcess create;
    create.start(QStringLiteral("tmux"), args);
    create.waitForFinished(3000);
    if (create.exitCode() != 0) {
        qWarning("tmux new-session %s failed: %s", qPrintable(name), create.readAllStandardError().constData());
        return false;
    }
    // The env and shell ride along as session options, so a later start can
    // tell whether the session already has the profile's environment and the
    // imported shell. Option commands take a pane target, hence the trailing colon.
    const QString target = QLatin1Char('=') + name + QLatin1Char(':');
    QProcess tagIt;
    tagIt.start(QStringLiteral("tmux"),
                baseArgs() << QStringLiteral("set-option") << QStringLiteral("-t") << target << QString::fromLatin1(kEnvOption)
                           << QString::fromUtf8(QJsonDocument(tag).toJson(QJsonDocument::Compact)) << QStringLiteral(";")
                           << QStringLiteral("set-option") << QStringLiteral("-t") << target << QString::fromLatin1(kShellOption)
                           << QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(shell)).toJson(QJsonDocument::Compact))
                           << QStringLiteral(";") << QStringLiteral("set-option") << QStringLiteral("-t") << target
                           << QStringLiteral("default-shell") << sh.program);
    tagIt.waitForFinished(2000);
    if (!m_copyOnSelect) {
        applyCopyBindings(); // the server may have just started, with tmux's bindings
    }
    if (!startCommand.isEmpty()) {
        // Typed into the shell rather than passed as the session command, so the
        // shell survives the agent exiting and resuming it is one keystroke away.
        submit(name, startCommand);
    }
    return true;
}

QStringList TmuxManager::sessionShell(const QString &name) const
{
    QProcess show;
    show.start(QStringLiteral("tmux"),
               baseArgs() << QStringLiteral("show-options") << QStringLiteral("-t") << (QLatin1Char('=') + name + QLatin1Char(':'))
                          << QStringLiteral("-qv") << QString::fromLatin1(kShellOption));
    show.waitForFinished(2000);
    QStringList shell;
    for (const QJsonValue &v : QJsonDocument::fromJson(show.readAllStandardOutput()).array()) {
        shell.append(v.toString());
    }
    return shell;
}

SessionBackend::Environment TmuxManager::sessionEnvironment(const QString &name) const
{
    QProcess show;
    show.start(QStringLiteral("tmux"),
               baseArgs() << QStringLiteral("show-options") << QStringLiteral("-t") << (QLatin1Char('=') + name + QLatin1Char(':'))
                          << QStringLiteral("-qv") << QString::fromLatin1(kEnvOption));
    show.waitForFinished(2000);
    Environment env;
    const QJsonObject tag = QJsonDocument::fromJson(show.readAllStandardOutput()).object();
    for (auto it = tag.begin(); it != tag.end(); ++it) {
        env.insert(it.key(), it.value().toString());
    }
    return env;
}

QStringList TmuxManager::sessionsIn(const QString &dir) const
{
    QProcess list;
    list.start(QStringLiteral("tmux"),
               baseArgs() << QStringLiteral("list-sessions") << QStringLiteral("-F") << QStringLiteral("#{session_name}:#{session_path}"));
    list.waitForFinished(2000);
    QStringList out;
    for (const QString &line : QString::fromUtf8(list.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        // Session names never contain ':' (see sessionName), paths may.
        const qsizetype colon = line.indexOf(QLatin1Char(':'));
        if (colon > 0 && Paths::same(line.mid(colon + 1), dir)) {
            out.append(line.left(colon));
        }
    }
    return out;
}

bool TmuxManager::renameSession(const QString &from, const QString &to)
{
    QProcess rename;
    rename.start(QStringLiteral("tmux"),
                 baseArgs() << QStringLiteral("rename-session") << QStringLiteral("-t") << (QLatin1Char('=') + from) << to);
    rename.waitForFinished(2000);
    m_pollStale = m_pollInFlight;
    return rename.exitStatus() == QProcess::NormalExit && rename.exitCode() == 0;
}

void TmuxManager::killSession(const QString &name)
{
    QProcess kill;
    kill.start(QStringLiteral("tmux"), baseArgs() << QStringLiteral("kill-session") << QStringLiteral("-t") << (QLatin1Char('=') + name));
    kill.waitForFinished(3000);
    m_pollStale = m_pollInFlight;
}

void TmuxManager::killAll()
{
    m_poll.stop();
    QProcess kill;
    kill.start(QStringLiteral("tmux"), baseArgs() << QStringLiteral("kill-server"));
    kill.waitForFinished(3000);
}

QString TmuxManager::attachHint(const QString &name) const
{
    return QStringLiteral("tmux -L %1 attach -t %2").arg(socketName(), name);
}

QStringList TmuxManager::attachCommand(const QString &name) const
{
    return QStringList{QStringLiteral("tmux")} + baseArgs()
        + QStringList{QStringLiteral("attach-session"), QStringLiteral("-t"), QLatin1Char('=') + name};
}

void TmuxManager::sendKeys(const QString &name, const QStringList &keys, bool literal)
{
    QStringList args = baseArgs() << QStringLiteral("send-keys") << QStringLiteral("-t") << (QLatin1Char('=') + name + QLatin1Char(':'));
    if (literal) {
        args << QStringLiteral("-l");
    }
    args << keys;
    QProcess::startDetached(QStringLiteral("tmux"), args);
}

void TmuxManager::submit(const QString &name, const QString &text, int enterDelayMs)
{
    if (enterDelayMs > 0) {
        sendKeys(name, {text}, true);
        QTimer::singleShot(enterDelayMs, this, [this, name] { sendKeys(name, {QStringLiteral("Enter")}); });
        return;
    }
    // One tmux invocation, so Enter cannot overtake the text.
    const QString target = QLatin1Char('=') + name + QLatin1Char(':');
    QProcess::startDetached(QStringLiteral("tmux"),
                            baseArgs() << QStringLiteral("send-keys") << QStringLiteral("-t") << target << QStringLiteral("-l") << text
                                       << QStringLiteral(";") << QStringLiteral("send-keys") << QStringLiteral("-t") << target
                                       << QStringLiteral("Enter"));
}

void TmuxManager::setCopyOnSelect(bool on)
{
    m_copyOnSelect = on;
    applyCopyBindings();
}

void TmuxManager::applyCopyBindings()
{
    auto tmux = [this](const QStringList &args, QByteArray *out = nullptr) {
        QProcess p;
        p.start(QStringLiteral("tmux"), baseArgs() + args);
        p.waitForFinished(2000);
        if (out) {
            *out = p.readAllStandardOutput();
        }
        return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    };
    QByteArray saved;
    if (!tmux({QStringLiteral("show-options"), QStringLiteral("-gqv"), QString::fromLatin1(kNoCopyOption)}, &saved)) {
        return; // no server yet: createSession applies them
    }
    saved = QByteArray::fromBase64(saved.trimmed());
    if (saved.isEmpty() == m_copyOnSelect) {
        return;
    }

    QByteArray bindings;
    if (m_copyOnSelect) {
        bindings = saved;
    } else {
        // The mouse bindings that end in a copy: a drag in copy mode, and a
        // double or triple click anywhere. Each is kept as list-keys prints it
        // (tmux's defaults differ between versions, and tmux.conf may change
        // them) and rebound to stop with the text still selected.
        for (const char *table : {"root", "copy-mode", "copy-mode-vi"}) {
            for (const char *key : {"MouseDragEnd1Pane", "DoubleClick1Pane", "TripleClick1Pane"}) {
                QByteArray line;
                if (tmux({QStringLiteral("list-keys"), QStringLiteral("-T"), QString::fromLatin1(table), QString::fromLatin1(key)},
                         &line)) {
                    saved += line;
                }
            }
        }
        bindings = saved;
        bindings.replace("copy-pipe-and-cancel", "stop-selection").replace("copy-selection-and-cancel", "stop-selection");
    }
    QTemporaryFile file;
    if (!file.open() || file.write(bindings) != bindings.size() || !file.flush()) {
        return;
    }
    QStringList args{QStringLiteral("source-file"), file.fileName(), QStringLiteral(";")};
    if (m_copyOnSelect) {
        args << QStringLiteral("set-option") << QStringLiteral("-gu") << QString::fromLatin1(kNoCopyOption);
    } else {
        // A user option keeps the originals for turning copying back on, even after an app restart.
        args << QStringLiteral("set-option") << QStringLiteral("-g") << QString::fromLatin1(kNoCopyOption)
             << QString::fromLatin1(saved.toBase64());
    }
    if (!tmux(args)) {
        qWarning("tmux: could not change the copy bindings");
    }
}

void TmuxManager::startPolling(int intervalMs)
{
    m_poll.start(intervalMs);
    poll();
}

void TmuxManager::poll()
{
    if (m_pollInFlight) {
        return;
    }
    m_pollInFlight = true;
    auto *proc = new QProcess(this);
    connect(proc, &QProcess::finished, this, [this, proc] {
        m_pollInFlight = false;
        if (std::exchange(m_pollStale, false)) {
            proc->deleteLater();
            poll();
            return;
        }
        QHash<QString, QStringList> out;
        const QList<QByteArray> lines = proc->readAllStandardOutput().split('\n');
        for (const QByteArray &line : lines) {
            // "name:1:command". Only the active pane of each session counts;
            // a user may split a session by hand.
            const qsizetype first = line.indexOf(':');
            const qsizetype second = first < 0 ? -1 : line.indexOf(':', first + 1);
            if (second == first + 2 && line.at(first + 1) == '1') {
                out.insert(QString::fromUtf8(line.left(first)), {QString::fromUtf8(line.mid(second + 1))});
            }
        }
        Q_EMIT foregroundProcesses(out);
        proc->deleteLater();
    });
    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) {
            return; // finished() follows
        }
        // No tmux, so no sessions; it may be installed before the next poll.
        proc->deleteLater();
        m_pollInFlight = false;
        m_pollStale = false;
        Q_EMIT foregroundProcesses({});
    });
    // Colons, not tabs, separate fields: tmux before 3.5 prints tabs in -F
    // output as '_'.
    proc->start(QStringLiteral("tmux"),
                baseArgs() << QStringLiteral("list-panes") << QStringLiteral("-a") << QStringLiteral("-F")
                           << QStringLiteral("#{session_name}:#{?#{&&:#{window_active},#{pane_active}},1,0}:#{pane_current_command}"));
}
