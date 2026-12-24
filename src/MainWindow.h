// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "AppController.h"

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QMainWindow>
#include <QPointer>

class GlobalHotkey;
class Notifier;
class QMenu;
class QQmlEngine;
class QQuickWidget;
class QSplitter;
class QStackedWidget;
class AppTheme;
class QTabWidget;
class AboutDialog;
class SettingsDialog;
class TerminalHost;
class TrayIcon;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(AppController *app, QWidget *parent = nullptr);

    // `token` proves a user asked (see WindowActivation); may be empty.
    void toggleVisible(const QString &token = QString());
    // A tray click deactivates the window before it arrives, so a window
    // that was active just before counts as active.
    void toggleFromTray();
    void reveal(const QString &token = QString());
    // checkouts | agents | docker | general; empty opens the first page.
    void openSettings(const QString &page);
    // The theme editor over Settings → General; empty edits the configured theme.
    void editTheme(const QString &id);
    void openAbout();

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    QQuickWidget *quick(const QString &file, QWidget *parent);
    void buildShortcuts();
    void buildTray();
    QTabWidget *shellTabs(int checkout);
    TerminalHost *agentTerminal(int checkout);
    TerminalHost *addShellTab(int checkout, const QString &title);
    void runInTerminal(int checkout, const QString &title, const QString &command);
    void syncCurrent();
    // Ends a closing checkout's terminals: its agent terminal and every shell tab.
    void closeTerminals(const QString &id);
    // The welcome screen while there are no checkouts, else the layout.
    void syncWelcome();
    // Asks before checkout changes end running work; true to go ahead.
    bool confirmChanges(const ChangeQuestion &question, QWidget *parent);
    // Asks what a switch to the backend `to` does with the sessions left behind.
    bool confirmBackend(const QString &to, QWidget *parent);
    void applyConfig();
    void syncTab();
    void syncAccents();
    void notify(const QVariantMap &item);
    void onNotificationAction(const QString &id, const QString &key);
    void updateStatsVisibility();
    void saveLayout();
    void applySettings(const QJsonObject &config);
    void selectTheme();
    void applyShortcuts();
#if defined(Q_OS_MACOS)
    void buildMenuBar();
    void syncCheckoutMenu();
    QMenu *m_checkoutMenu = nullptr;
    QAction *m_checkoutMenuEnd = nullptr; // the separator below the checkouts
#endif
    QHash<QString, QAction *> m_shortcuts;
    QString m_trayMessageItem; // the attention item the last tray message shows
    // Quits after asking whether the agent sessions should stop too.
    void confirmQuit();

    AppController *m_app;
    QQmlEngine *m_engine;
    AppTheme *m_theme = nullptr;
    QStackedWidget *m_frame; // the welcome screen or the layout
    QWidget *m_layout;
    QQuickWidget *m_welcome = nullptr;
    QStackedWidget *m_pages;
    QStackedWidget *m_shellStack;
    QStackedWidget *m_agentStack;
    QQuickWidget *m_rail;
    QList<QSplitter *> m_splitters;
    // By Checkout::id, which survives renames and reordering.
    QHash<QString, QTabWidget *> m_shellTabs;
    QHash<QString, TerminalHost *> m_agentTerms;
    TrayIcon *m_tray = nullptr;
    Notifier *m_notifier = nullptr;
    GlobalHotkey *m_hotkeys = nullptr;
    // From the notification whose action comes next.
    QString m_notificationToken;
    QPointer<SettingsDialog> m_settings;
    QPointer<AboutDialog> m_about;
    // The answer confirmBackend() got, for the save that follows.
    AppController::BackendSwitch m_backendSwitch = AppController::BackendSwitch::Finish;
    bool m_quitting = false;
    bool m_confirmingQuit = false;
    QElapsedTimer m_deactivated;
};
