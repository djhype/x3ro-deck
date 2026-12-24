// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QFrame>
#include <QKeySequence>
#include <QStringList>

#include <functional>

struct TerminalProfile;
class QLabel;
class QVBoxLayout;
class TerminalChannel;
class TerminalView;

// Hosts one TerminalView, running the program in a local PTY or reading a
// direct channel.
class TerminalHost : public QFrame
{
    Q_OBJECT
public:
    // A login shell in `dir`.
    static TerminalHost *shell(const QString &dir, QWidget *parent = nullptr);
    // Opens a direct channel at the given grid size, or returns null to run
    // the program instead.
    using ChannelFactory = std::function<TerminalChannel *(int rows, int cols, QObject *parent)>;

    // `argv` is asked at every (re)start, so it may change in between. The
    // terminal reads `direct`'s channel instead when it gives one.
    static TerminalHost *program(std::function<QStringList()> argv, QWidget *parent = nullptr, ChannelFactory direct = {});

    // Keys the window handles itself; the terminal lets them through.
    static void setAppShortcuts(const QList<QKeySequence> &shortcuts);
    // History lines a terminal keeps when the profile sets none.
    static void setScrollbackLines(int lines);
    static void setCopyOnSelect(bool on);
    // Imported terminal settings: open terminals take the appearance and
    // scrollback at once, and new shells run the profile's shell.
    static void setProfile(const TerminalProfile &profile);
    // Replaces every local shell with this channel (the --demo transcript).
    static void setChannelOverride(std::function<TerminalChannel *(QObject *parent)> make);
    static const TerminalProfile &profile();
    ~TerminalHost() override;

    void sendInput(const QString &text);
    QString foregroundProcessName() const;
    bool isAlive() const;
    // Restart the program or shell after it exited.
    void respawn();
    // Ends a local program and everything it started; the terminal stays
    // closed. A direct channel (a session's stream) only detaches.
    void terminate();
    void setAccent(const QString &state); // "", "attention", "focus"
    void focusTerminal();

Q_SIGNALS:
    void exited();

private:
    TerminalHost(QWidget *parent);
    void spawn();
    void showError(const QString &text);
    void applyProfile();

    QString m_dir;
    std::function<QStringList()> m_argv; // unset: the profile's shell
    TerminalView *m_view = nullptr;
    ChannelFactory m_direct;
    TerminalChannel *m_channel = nullptr;
    QVBoxLayout *m_layout;
    QLabel *m_placeholder;
};
