// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

#include "AppController.h"
#include "AttachClient.h"
#include "DemoMode.h"
#include "MainWindow.h"
#include "SingleInstance.h"
#include "TerminalHost.h"

#include <QApplication>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

#if defined(_WIN32)
#include <shobjidl.h>
#endif

int main(int argc, char *argv[])
{
    // `x3ro-deck attach <checkout>` is a terminal client: no window, no
    // single-instance guard.
    if (argc > 1 && qstrcmp(argv[1], "attach") == 0) {
        return runAttach(argc - 1, argv + 1);
    }
#if defined(_WIN32)
    // Groups the windows under one taskbar entry with the app's icon, and
    // names the app in toast notifications.
    SetCurrentProcessExplicitAppUserModelID(L"life.x3ro.deck");
#endif

#if defined(Q_OS_MACOS)
    // Finder and the Dock start apps with launchd's PATH, which lacks
    // Homebrew, where tmux, gh and docker usually live.
    QStringList path = qEnvironmentVariable("PATH").split(QLatin1Char(':'), Qt::SkipEmptyParts);
    for (const char *dir : {"/opt/homebrew/bin", "/usr/local/bin"}) {
        if (!path.contains(QLatin1String(dir)) && QFileInfo(QLatin1String(dir)).isDir()) {
            path.append(QLatin1String(dir));
        }
    }
    qputenv("PATH", path.join(QLatin1Char(':')).toLocal8Bit());
#endif

    // Qt's platform plugins consume these while the application starts.
    const QString token = qEnvironmentVariable("XDG_ACTIVATION_TOKEN", qEnvironmentVariable("DESKTOP_STARTUP_ID"));

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("x3ro-deck"));
    QApplication::setApplicationDisplayName(QStringLiteral("X3RO Deck"));
    QApplication::setOrganizationDomain(QStringLiteral("x3ro.dev"));
    QApplication::setOrganizationName(QStringLiteral("x3ro-deck")); // QSettings → ~/.config/x3ro-deck/x3ro-deck.conf
    QApplication::setDesktopFileName(QStringLiteral("x3ro-deck"));
    QApplication::setApplicationVersion(QStringLiteral("0.1.0"));
    QApplication::setQuitOnLastWindowClosed(false);

    // Resolved now, while it still names the file: `cmake --install` replaces
    // the binary under a running instance, and a restart should run the new one.
    const QString executable = QApplication::applicationFilePath();

    // --demo: made-up data for screenshots. It skips the single-instance
    // guard and keeps QSettings in a temporary folder, so it neither talks to
    // a running X3RO Deck nor touches ~/.config/x3ro-deck.
    const bool demo = QApplication::arguments().contains(QStringLiteral("--demo"));
    QTemporaryDir demoSettings;
    if (demo) {
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, demoSettings.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, demoSettings.path());
        AppController::enableDemo();
        TerminalHost::setChannelOverride([](QObject *parent) { return new DemoChannel(DemoMode::shellTranscript(), parent); });
    } else if (const QString dir = qEnvironmentVariable("X3RO_DECK_CONFIG_DIR"); !dir.isEmpty()) {
        // A private config (scripts/dev-run.sh) takes the QSettings along, so
        // a dev build never shares layout, agent picks or pending session
        // resumes with the installed app.
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir);
    }

    // A second launch raises the running window instead of starting another.
    // The activation token lets the compositor hand focus to that window.
    SingleInstance instance;
    QString instanceError;
    switch (demo ? SingleInstance::Result::Primary : instance.claim(QApplication::arguments().mid(1), token, &instanceError)) {
    case SingleInstance::Result::Forwarded:
        return 0;
    case SingleInstance::Result::Failed:
        // Running unguarded beats not running at all.
        std::fprintf(stderr, "x3ro-deck: single-instance check failed: %s\n", qPrintable(instanceError));
        break;
    case SingleInstance::Result::Primary:
        break;
    }

    int exitCode = 0;
    bool restart = false;
    {
        AppController controller;
        MainWindow window(&controller);
        QObject::connect(&instance, &SingleInstance::activateRequested, &window,
                         [&window](const QStringList &, const QString &token) { window.reveal(token); });

        controller.start();
        window.show();

        // Development flags. --screenshot <file> [delay-ms] renders the window,
        // or the dialog open over it, saves it and quits.
        const QStringList args = QApplication::arguments();
        if (const qsizetype tab = args.indexOf(QStringLiteral("--tab")); tab >= 0 && tab + 1 < args.size()) {
            controller.setTab(args.at(tab + 1));
        }
        if (const qsizetype sel = args.indexOf(QStringLiteral("--select")); sel >= 0 && sel + 1 < args.size()) {
            controller.select(args.at(sel + 1).toInt());
        }
        if (const qsizetype settings = args.indexOf(QStringLiteral("--settings")); settings >= 0) {
            window.openSettings(settings + 1 < args.size() ? args.at(settings + 1) : QString());
        }
        if (const qsizetype edit = args.indexOf(QStringLiteral("--edit-theme")); edit >= 0) {
            window.editTheme(edit + 1 < args.size() && !args.at(edit + 1).startsWith(QLatin1Char('-')) ? args.at(edit + 1) : QString());
        }
        if (args.contains(QStringLiteral("--about"))) {
            window.openAbout();
        }
        const qsizetype shot = args.indexOf(QStringLiteral("--screenshot"));
        if (shot >= 0 && shot + 1 < args.size()) {
            const QString path = args.at(shot + 1);
            const int delay = shot + 2 < args.size() ? args.at(shot + 2).toInt() : 6000;
            QTimer::singleShot(delay, &window, [&window, path] {
                QWidget *modal = QApplication::activeModalWidget();
                (modal ? modal : &window)->grab().save(path);
                QApplication::quit();
            });
        }
        exitCode = app.exec();
        restart = window.restartRequested();
    }
    // The hook socket closed with the controller; with the instance lock
    // released too, the new instance gets both.
    if (restart) {
        instance.release();
        QProcess::startDetached(executable, {});
    }
    return exitCode;
}
