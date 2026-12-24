# Changelog

All notable changes to x3ro deck are recorded here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added

- Edits of `config.json` apply while x3ro deck runs. One that would remove,
  disable or move a checkout asks first, and a file with a mistake in it
  changes nothing until it is fixed.
- "Check again" beside a missing tool. A tool installed while x3ro deck runs
  is also found when you open Settings or return to the window.

### Changed

- No setting needs a restart any more, and the "Restart X3RO Deck" question is
  gone:
  - Checkouts can be added, removed, renamed, moved and reordered while the
    others keep their agents, shell tabs and scrollback. A renamed checkout
    keeps its running agent. Removing one, or moving it to another folder,
    ends its agent session and shell tabs after a confirmation; removing also
    stops its containers.
  - Switching the session backend happens in place, with the same choice as
    before: let running sessions finish, or restart the agents now.
  - The welcome screen opens the picked checkouts right away, and comes back
    when the last checkout is removed.
  - A rebound global show/hide shortcut works at once on macOS and Windows. On
    Linux the desktop's shortcut settings own it after the first confirmation.
- Cancel in a confirmation from Settings goes back to Settings instead of
  dropping the edits, and Settings asks before it overwrites a `config.json`
  that changed while it was open.

## [0.3.0] - 2026-12-16

### Added

- Disable a checkout: Settings → Checkouts → General → Enabled. Turning it
  off, after a confirmation, ends the checkout's agent session and shell tabs
  along with every process running in them, and stops its containers. Until
  it is turned back on, nothing starts for it, and its Docker and Agents
  pages say it is disabled. Neither change needs a restart, and turning it
  back on starts its agent session again.

## [0.2.0] - 2026-12-08

### Added

- Copy on select: selecting text with the mouse in an agent or shell
  terminal copies it to the clipboard, on every OS. Settings → General →
  Selection turns it off.

### Changed

- About shows the exact version: a pre-release keeps its `-rc.N`, and a
  build from an untagged commit adds the commits since the last release and
  its hash (`0.1.1+12.gabc1234`).

### Fixed

- Text a program copies with OSC 52, such as a tmux selection or an editor's
  yank, reaches the clipboard. Requests to read the clipboard are refused.

## [0.1.1] - 2026-11-25

### Added

- Quick commands per checkout: a checkout's own `quickCommands` show next to
  the global ones, and one with a global command's label replaces it.
  Settings → Checkouts edits them.

### Changed

- Settings → Checkouts groups each checkout's options in General, Coding
  Agent and Docker tabs.

### Fixed

- Windows: git, gh, the compose command and the agent CLIs no longer all
  count as missing.
- macOS: Ctrl+C and the other Ctrl keys reach the program in the built-in
  terminal; ⌘ copies, pastes and runs the window's shortcuts.
- macOS: the session daemon starts reliably when it detaches.
- Linux: the package repositories get their first build; 0.1.0 failed on
  the openSUSE Build Service.

## [0.1.0] - 2026-11-19

First release.

### Added

- Agent sessions for Claude Code, Codex or any CLI per checkout, in tmux or
  the bundled session daemon (`x3ro-deck-sessiond`), with a built-in terminal
  and `x3ro-deck attach` from any terminal.
- NEEDS YOU: permission prompts, questions, finished turns and unhealthy
  containers, with Allow/Deny from the window, desktop notifications and the
  tray.
- Hook installer for Claude Code and Codex in Settings → Agents.
- Docker panel per checkout: compose files, profiles, env file and project
  name; containers matched by compose labels; browser links for published
  ports and for dev servers started in the checkout.
- Quick commands detected from Makefile, package.json, justfile, Taskfile,
  mise, Cargo, Go, Deno, pyproject (uv, poetry, poe), tox, nox, Composer,
  Laravel, Rake, Gradle and Maven, with pin and hide.
- Terminal settings import from Konsole, kitty, Ghostty, Alacritty, GNOME
  Terminal, GNOME Console, Ptyxis, MATE Terminal, xfce4-terminal, COSMIC
  Terminal, iTerm2, Terminal.app, Windows Terminal and Console Host.
- Themes: Cyberdecker and Cyberdecker Light, a System theme that follows
  light and dark mode, user themes and a theme editor.
- Rebindable shortcuts, a global show/hide hotkey, and a macOS menu bar.
- First-run welcome screen with git worktree discovery.
- `--demo` mode for screenshots.

### Packages

- Linux: signed pacman, apt, dnf and zypper repositories for Arch, Debian 12
  and 13, Ubuntu 24.04 to 26.10, Fedora 41 to 44 and openSUSE Tumbleweed,
  set up by `install.sh` from https://deck.x3ro.life/, plus a binary tarball.
- macOS 12 and later: a universal DMG (Apple silicon and Intel).
- Windows 10 and 11: an installer, also set up by `install.ps1`.
- The macOS and Windows builds are not code-signed yet; the README shows how
  to open them the first time.
