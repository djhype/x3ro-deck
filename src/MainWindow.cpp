// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MainWindow.h"

#include "AboutDialog.h"
#include "AppController.h"
#include "AppTheme.h"
#include "GlobalHotkey.h"
#include "Notifier.h"
#include "SettingsDialog.h"
#include "Shortcuts.h"
#include "TerminalHost.h"
#include "TerminalProfile.h"
#include "TerminalSettings.h"
#include "ThemeEditor.h"
#include "TrayIcon.h"
#include "WindowActivation.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QSystemTrayIcon>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace
{
const QStringList kShells{QStringLiteral("zsh"), QStringLiteral("bash"), QStringLiteral("fish"), QStringLiteral("sh")};

QString stateText(const QString &state)
{
    if (state == QLatin1String("working")) return QStringLiteral("working");
    if (state == QLatin1String("permission")) return QStringLiteral("needs permission");
    if (state == QLatin1String("question")) return QStringLiteral("has a question");
    if (state == QLatin1String("done")) return QStringLiteral("done, waiting for you");
    return QStringLiteral("ready");
}

// A new shell tab's title: the imported shell's name.
QString shellTitle()
{
    const QString name = QFileInfo(TerminalHost::profile().shell.value(0)).fileName();
    return name.isEmpty() ? QStringLiteral("shell") : name;
}
} // namespace

MainWindow::MainWindow(AppController *app, QWidget *parent)
    : QMainWindow(parent)
    , m_app(app)
    , m_engine(new QQmlEngine(this))
{
    setWindowTitle(QStringLiteral("X3RO Deck"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("x3ro-deck"), QIcon(QStringLiteral(":/data/icons/x3ro-deck.svg"))));
    resize(1600, 980);
    TerminalHost::setScrollbackLines(m_app->config().terminalScrollback);
    TerminalHost::setCopyOnSelect(m_app->config().copyOnSelect);
    connect(m_app->terminalSettings(), &TerminalSettings::changed, this, [](const TerminalProfile &p) { TerminalHost::setProfile(p); });
    TerminalHost::setProfile(m_app->terminalSettings()->current());

    m_theme = new AppTheme(this);
    selectTheme();
    setStyleSheet(m_theme->styleSheet());
    connect(m_theme, &AppTheme::changed, this, [this] {
        setStyleSheet(m_theme->styleSheet());
        for (QQuickWidget *w : findChildren<QQuickWidget *>()) {
            w->setClearColor(m_theme->color(QStringLiteral("bg1")));
        }
    });

    m_engine->rootContext()->setContextProperty(QStringLiteral("app"), m_app);
    m_engine->rootContext()->setContextProperty(QStringLiteral("appTheme"), m_theme);

    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("central"));
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *topBar = quick(QStringLiteral("TopBar.qml"), central);
    topBar->setFixedHeight(64);
    root->addWidget(topBar);

    auto *body = new QSplitter(Qt::Horizontal, central);
    body->setObjectName(QStringLiteral("bodySplit"));
    body->setChildrenCollapsible(false);
    root->addWidget(body, 1);

    auto *checkoutRail = quick(QStringLiteral("CheckoutRail.qml"), body);
    checkoutRail->setMinimumWidth(220);
    checkoutRail->setMaximumWidth(340);
    body->addWidget(checkoutRail);

    auto *center = new QWidget(body);
    center->setMinimumWidth(760);
    auto *centerLayout = new QVBoxLayout(center);
    centerLayout->setContentsMargins(0, 0, 0, 0);
    centerLayout->setSpacing(0);
    auto *header = quick(QStringLiteral("ContextHeader.qml"), center);
    header->setFixedHeight(84);
    centerLayout->addWidget(header);

    m_pages = new QStackedWidget(center);
    centerLayout->addWidget(m_pages, 1);

    // Docker page: dashboard above, shell tabs below.
    auto *dockerPage = new QSplitter(Qt::Vertical, m_pages);
    dockerPage->setObjectName(QStringLiteral("dockerSplit"));
    dockerPage->setChildrenCollapsible(false);
    auto *dockerPanel = quick(QStringLiteral("DockerPanel.qml"), dockerPage);
    dockerPanel->setMinimumHeight(220);
    dockerPage->addWidget(dockerPanel);
    m_shellStack = new QStackedWidget(dockerPage);
    m_shellStack->setObjectName(QStringLiteral("shellStack"));
    dockerPage->addWidget(m_shellStack);
    dockerPage->setStretchFactor(0, 3);
    dockerPage->setStretchFactor(1, 2);
    m_pages->addWidget(dockerPage);

    // Agents page: the agent's session beside its session details.
    auto *agentsPage = new QSplitter(Qt::Horizontal, m_pages);
    agentsPage->setObjectName(QStringLiteral("agentsSplit"));
    agentsPage->setChildrenCollapsible(false);
    m_agentStack = new QStackedWidget(agentsPage);
    m_agentStack->setObjectName(QStringLiteral("agentStack"));
    agentsPage->addWidget(m_agentStack);
    auto *session = quick(QStringLiteral("SessionPanel.qml"), agentsPage);
    session->setMinimumWidth(280);
    session->setMaximumWidth(420);
    agentsPage->addWidget(session);
    agentsPage->setStretchFactor(0, 1);
    agentsPage->setStretchFactor(1, 0);
    m_pages->addWidget(agentsPage);

    // A disabled checkout shows this in place of either page.
    m_pages->addWidget(quick(QStringLiteral("DisabledCheckout.qml"), m_pages));

    body->addWidget(center);

    m_rail = quick(QStringLiteral("NeedsYouRail.qml"), body);
    m_rail->setMinimumWidth(300);
    m_rail->setMaximumWidth(480);
    body->addWidget(m_rail);

    body->setStretchFactor(0, 0);
    body->setStretchFactor(1, 1);
    body->setStretchFactor(2, 0);
    body->setSizes({250, 1000, 350});
    agentsPage->setSizes({1000, 320});

    m_frame = new QStackedWidget(this);
    m_layout = central;
    m_frame->addWidget(central);
    setCentralWidget(m_frame);
    syncWelcome();
    connect(m_app, &AppController::firstRunChanged, this, &MainWindow::syncWelcome);
    connect(m_app, &AppController::welcomeFolderRequested, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("Choose a checkout"), QDir::homePath());
        m_app->setWelcomeFolder(dir);
    });
    connect(m_app, &AppController::welcomeFailed, this, [this](const QString &error) {
        QMessageBox::warning(this, QStringLiteral("X3RO Deck"), QStringLiteral("Could not save the checkouts.\n\n%1").arg(error));
    });

    // Window geometry and every splitter position survive restarts.
    QSettings settings;
    restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray());
    m_splitters = {body, dockerPage, agentsPage};
    for (QSplitter *sp : std::as_const(m_splitters)) {
        sp->restoreState(settings.value(QStringLiteral("splitter/") + sp->objectName()).toByteArray());
    }

    connect(m_app, &AppController::configChanged, this, &MainWindow::applyConfig);
    connect(m_app, &AppController::currentChanged, this, &MainWindow::syncCurrent);
    connect(m_app, &AppController::tabChanged, this, &MainWindow::syncTab);
    connect(m_app, &AppController::agentStateChanged, this, &MainWindow::syncAccents);
    connect(m_app, &AppController::checkoutClosing, this, &MainWindow::closeTerminals);
    connect(m_app, &AppController::checkoutEnabledChanged, this, &MainWindow::syncTab);
    connect(m_app, &AppController::runInTerminal, this, &MainWindow::runInTerminal);
    connect(m_app, &AppController::focusAgentTerminal, this, [this](int i) {
        if (TerminalHost *t = agentTerminal(i)) {
            QTimer::singleShot(0, t, &TerminalHost::focusTerminal);
        }
    });
    m_app->setConfirm([this](const ChangeQuestion &question) {
        ChangeQuestion q = question;
        q.details.prepend(QStringLiteral("config.json was edited. "));
        return confirmChanges(q, m_settings ? static_cast<QWidget *>(m_settings) : this);
    });
    m_notifier = Notifier::create(this);
    connect(m_notifier, &Notifier::activationToken, this, [this](const QString &, const QString &token) { m_notificationToken = token; });
    connect(m_notifier, &Notifier::actionInvoked, this, &MainWindow::onNotificationAction);
    connect(m_app, &AppController::attentionRaised, this, &MainWindow::notify);
    connect(m_app, &AppController::railVisibleChanged, this, [this] { m_rail->setVisible(m_app->railVisible()); });
    connect(m_app, &AppController::settingsRequested, this, &MainWindow::openSettings);
    connect(m_app, &AppController::totalsChanged, this, [this] {
        if (m_tray) {
            m_tray->setNeedsYou(m_app->needsYou());
        }
    });
    connect(qApp, &QApplication::aboutToQuit, this, [this] {
        m_quitting = true;
        saveLayout();
    });

    // Agent sessions start with the app; the terminals that attach to them
    // load on first view.
    for (int i = 0; i < m_app->checkoutCount(); ++i) {
        m_app->ensureAgentSession(i);
    }

    buildShortcuts();
    buildTray();
    syncCurrent();
    syncTab();
}

QQuickWidget *MainWindow::quick(const QString &file, QWidget *parent)
{
    auto *w = new QQuickWidget(m_engine, parent);
    w->setResizeMode(QQuickWidget::SizeRootObjectToView);
    w->setClearColor(m_theme->color(QStringLiteral("bg1")));
    w->setSource(QUrl(QStringLiteral("qrc:/qml/") + file));
    for (const QQmlError &e : w->errors()) {
        qWarning("%s", qPrintable(e.toString()));
    }
    return w;
}

void MainWindow::buildShortcuts()
{
    auto add = [this](const QString &id, auto fn) {
        auto *a = new QAction(this);
        a->setShortcutContext(Qt::WindowShortcut);
        connect(a, &QAction::triggered, this, fn);
        addAction(a);
        m_shortcuts.insert(id, a);
    };
    for (int i = 0; i < 9; ++i) {
        add(QStringLiteral("select-%1").arg(i + 1), [this, i] {
            if (i < m_app->checkoutCount()) {
                m_app->select(i);
            }
        });
    }
    auto step = [this](int delta) {
        const int n = m_app->checkoutCount();
        if (n > 0) {
            m_app->select((m_app->currentIndex() + delta + n) % n);
        }
    };
    add(QStringLiteral("next-checkout"), [step] { step(1); });
    add(QStringLiteral("previous-checkout"), [step] { step(-1); });
    add(QStringLiteral("docker-tab"), [this] { m_app->setTab(QStringLiteral("docker")); });
    add(QStringLiteral("agents-tab"), [this] { m_app->setTab(QStringLiteral("agents")); });
    add(QStringLiteral("toggle-rail"), [this] { m_app->toggleRail(); });
    add(QStringLiteral("new-shell"), [this] {
        m_app->setTab(QStringLiteral("docker"));
        if (TerminalHost *t = addShellTab(m_app->currentIndex(), shellTitle())) {
            t->focusTerminal();
        }
    });
    add(QStringLiteral("next-attention"), [this] {
        if (m_app->attentionModel()->rowCount() > 0) {
            m_app->attentionAction(m_app->attentionModel()->row(0).value(QStringLiteral("id")).toString(), QStringLiteral("open"));
        }
    });
    add(QStringLiteral("settings"), [this] { openSettings(QString()); });
    add(QStringLiteral("quit"), [this] { confirmQuit(); });
    // Also in the window, for desktops without the global shortcuts portal.
    add(QStringLiteral("toggle-window"), [this] { toggleVisible(); });
    for (const Shortcuts::Action &a : Shortcuts::actions()) {
        if (QAction *action = m_shortcuts.value(a.id)) {
            action->setText(a.label);
        }
    }
    applyShortcuts();
#if defined(Q_OS_MACOS)
    buildMenuBar();
    connect(m_app, &AppController::checkoutsChanged, this, &MainWindow::syncCheckoutMenu);
#endif

    // The binding is the portal's preferred trigger the first time; after
    // that the desktop's own shortcut settings own it. Elsewhere
    // applyShortcuts() rebinds it.
    m_hotkeys = GlobalHotkey::create(this);
    for (const Shortcuts::Action &a : Shortcuts::actions()) {
        if (a.global) {
            m_hotkeys->add(a.id, a.label, Shortcuts::binding(m_app->config().shortcuts, a.id));
        }
    }
    connect(m_hotkeys, &GlobalHotkey::activated, this, [this](const QString &id, const QString &token) {
        if (id == QLatin1String("toggle-window")) {
            toggleVisible(token);
        }
    });
    if (!AppController::demo()) {
        m_hotkeys->start();
    }
}

#if defined(Q_OS_MACOS)
// The macOS menu bar. Qt moves the About, Preferences and Quit roles into
// the app menu; the same actions as the shortcuts, so rebinding them in
// Settings updates the menus.
void MainWindow::buildMenuBar()
{
    auto *bar = new QMenuBar(nullptr); // parentless: the one global menu bar
    auto *app = bar->addMenu(QStringLiteral("x3ro deck"));
    auto *about = app->addAction(QStringLiteral("About x3ro deck"), this, &MainWindow::openAbout);
    about->setMenuRole(QAction::AboutRole);
    QAction *settings = m_shortcuts.value(QStringLiteral("settings"));
    settings->setText(QStringLiteral("Settings…"));
    settings->setMenuRole(QAction::PreferencesRole);
    app->addAction(settings);
    QAction *quit = m_shortcuts.value(QStringLiteral("quit"));
    quit->setText(QStringLiteral("Quit x3ro deck"));
    quit->setMenuRole(QAction::QuitRole);
    app->addAction(quit);

    m_checkoutMenu = bar->addMenu(QStringLiteral("Checkout"));
    m_checkoutMenuEnd = m_checkoutMenu->addSeparator();
    for (const char *id : {"next-checkout", "previous-checkout", "new-shell"}) {
        m_checkoutMenu->addAction(m_shortcuts.value(QLatin1String(id)));
    }
    syncCheckoutMenu();
    auto *window = bar->addMenu(QStringLiteral("Window"));
    for (const char *id : {"docker-tab", "agents-tab", "toggle-rail", "next-attention", "toggle-window"}) {
        window->addAction(m_shortcuts.value(QLatin1String(id)));
    }
    for (QAction *a : {settings, quit}) {
        a->setShortcutContext(Qt::ApplicationShortcut);
    }
}

// Lists the first nine checkouts, whose actions the number keys trigger.
void MainWindow::syncCheckoutMenu()
{
    for (int i = 0; i < 9; ++i) {
        QAction *select = m_shortcuts.value(QStringLiteral("select-%1").arg(i + 1));
        m_checkoutMenu->removeAction(select);
        if (i < m_app->checkoutCount()) {
            select->setText(m_app->checkout(i).cfg.name);
            m_checkoutMenu->insertAction(m_checkoutMenuEnd, select);
        }
    }
}
#endif

void MainWindow::applyShortcuts()
{
    const QHash<QString, QKeySequence> keys = Shortcuts::bindings(m_app->config().shortcuts);
    QList<QKeySequence> reserved;
    for (auto it = m_shortcuts.cbegin(); it != m_shortcuts.cend(); ++it) {
        const QKeySequence seq = keys.value(it.key());
        it.value()->setShortcut(seq);
        if (!seq.isEmpty()) {
            reserved.append(seq);
        }
    }
    if (m_hotkeys) {
        for (const Shortcuts::Action &a : Shortcuts::actions()) {
            if (a.global) {
                m_hotkeys->rebind(a.id, keys.value(a.id));
            }
        }
    }
    // The terminals hand these to the window instead of the program in them.
    TerminalHost::setAppShortcuts(reserved);
}

void MainWindow::buildTray()
{
    m_tray = new TrayIcon(windowIcon(), this);
    m_tray->setNeedsYou(m_app->needsYou());
    m_tray->setWindowVisible(isVisible());
    connect(m_tray, &TrayIcon::toggleRequested, this, &MainWindow::toggleFromTray);
    // Queued: the prompt must not run inside the tray menu's activation.
    connect(m_tray, &TrayIcon::quitRequested, this, &MainWindow::confirmQuit, Qt::QueuedConnection);
    connect(m_tray, &TrayIcon::aboutRequested, this, &MainWindow::openAbout, Qt::QueuedConnection);
    // The stand-in for notifications: a click opens the item, as a body click would.
    connect(m_tray, &TrayIcon::messageClicked, this, [this] {
        if (!m_trayMessageItem.isEmpty()) {
            onNotificationAction(std::exchange(m_trayMessageItem, QString()), Notifier::defaultAction());
        }
    });
    m_tray->show();
}

void MainWindow::confirmQuit()
{
    if (m_confirmingQuit) {
        return;
    }
    m_confirmingQuit = true;
    QStringList running;
    for (int i = 0; i < m_app->checkoutCount(); ++i) {
        const Checkout &c = m_app->checkout(i);
        if (c.agent.running) {
            running.append(QStringLiteral("• %1 · %2, %3").arg(c.cfg.name, m_app->profile(i).label, stateText(c.agent.state)));
        }
    }
    QMessageBox box(this);
    box.setIcon(QMessageBox::Question);
    box.setWindowTitle(QStringLiteral("Quit X3RO Deck"));
    box.setText(QStringLiteral("Stop the agents too?"));
    box.setInformativeText(
        (running.isEmpty() ? QStringLiteral("No agent is running.") : QStringLiteral("Running now:\n") + running.join(QLatin1Char('\n')))
        + QStringLiteral("\n\nStopping ends every agent session, so the next launch starts each checkout's agent fresh. "
                         "Kept agents carry on, and the next launch reattaches to them."));
    QPushButton *stop = box.addButton(QStringLiteral("Stop agents and quit"), QMessageBox::DestructiveRole);
    QPushButton *keep = box.addButton(QStringLiteral("Quit, keep agents"), QMessageBox::AcceptRole);
    box.setEscapeButton(box.addButton(QMessageBox::Cancel));
    box.setDefaultButton(keep);
    box.exec();
    m_confirmingQuit = false;
    if (box.clickedButton() != stop && box.clickedButton() != keep) {
        return;
    }
    // Set before the attached terminals exit, so none recreates its session.
    m_quitting = true;
    if (box.clickedButton() == stop) {
        m_app->sessions()->killAll();
    }
    qApp->quit();
}

void MainWindow::openAbout()
{
    if (m_about) {
        m_about->raise();
        m_about->activateWindow();
        return;
    }
    // Over Settings when it is open, so it stays in front of it.
    QWidget *parent = m_settings ? static_cast<QWidget *>(m_settings) : this;
    if (parent == this) {
        reveal();
    }
    auto *dialog = new AboutDialog(m_theme->color(QStringLiteral("cyan")), parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    m_about = dialog;
    dialog->open();
}

void MainWindow::openSettings(const QString &page)
{
    if (AppController::demo()) {
        return; // the demo never reads or writes the real config
    }
    if (m_settings) {
        m_settings->showPage(page);
        m_settings->raise();
        m_settings->activateWindow();
        return;
    }
    QString error;
    const QJsonObject config = Config::readJson(&error);
    if (!error.isEmpty()) {
        // Saving the form over a file it could not parse would lose the file's contents.
        if (QMessageBox::warning(this, QStringLiteral("Settings"), error + QStringLiteral("\n\nFix the file in a text editor first."),
                                 QMessageBox::Open | QMessageBox::Cancel, QMessageBox::Open)
            == QMessageBox::Open) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(Config::configPath()));
        }
        return;
    }
    reveal();
    auto *dialog = new SettingsDialog(config, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    if (m_app->currentIndex() < m_app->checkoutCount()) {
        dialog->selectCheckout(m_app->checkout(m_app->currentIndex()).cfg.name);
    }
    dialog->showPage(page);
    const auto fillDependencies = [this, dialog] {
        dialog->setDependencies(m_app->dependencyChecker()->list(), m_app->dependencyChecker()->ready());
    };
    fillDependencies();
    m_app->recheckDependencies();
    connect(m_app, &AppController::dependenciesChanged, dialog, fillDependencies);
    dialog->setConfirm([this, dialog, opened = ConfigWatcher::read()](const QJsonObject &next) {
        // Saving writes the whole file, so an edit made meanwhile would be lost.
        if (ConfigWatcher::read() != opened) {
            QMessageBox box(dialog);
            box.setIcon(QMessageBox::Warning);
            box.setWindowTitle(QStringLiteral("Settings"));
            box.setText(QStringLiteral("config.json changed while Settings was open."));
            box.setInformativeText(QStringLiteral("Saving replaces those changes with what Settings shows."));
            QPushButton *save = box.addButton(QStringLiteral("Save anyway"), QMessageBox::DestructiveRole);
            box.setDefaultButton(box.addButton(QMessageBox::Cancel));
            box.exec();
            if (box.clickedButton() != save) {
                return false;
            }
        }
        const Config c = Config::parse(next);
        return confirmChanges(m_app->questionFor(c.checkouts), dialog) && confirmBackend(c.sessionBackend, dialog);
    });
    connect(dialog, &QDialog::accepted, this, [this, dialog] { applySettings(dialog->config()); });
    connect(dialog, &SettingsDialog::aboutRequested, this, &MainWindow::openAbout);
    // The theme picker previews live; Cancel puts the saved theme back.
    connect(dialog, &SettingsDialog::themePreview, m_theme, &AppTheme::select);
    connect(dialog, &QDialog::rejected, this, &MainWindow::selectTheme);
    connect(dialog, &SettingsDialog::editThemeRequested, this, &MainWindow::editTheme);
    m_settings = dialog;
    dialog->open();
}

void MainWindow::editTheme(const QString &id)
{
    if (!m_settings) {
        openSettings(QStringLiteral("general"));
    }
    SettingsDialog *settings = m_settings;
    if (!settings) {
        return;
    }
    auto *editor = new ThemeEditor(m_theme, id.isEmpty() ? m_app->config().theme : id, settings);
    editor->setAttribute(Qt::WA_DeleteOnClose);
    connect(editor, &ThemeEditor::saved, settings, &SettingsDialog::themesChanged);
    // Cancel: back to what the picker shows.
    connect(editor, &QDialog::rejected, settings, &SettingsDialog::previewTheme);
    editor->open();
}

void MainWindow::selectTheme()
{
    const Config &c = m_app->config();
    m_theme->select(c.theme, c.themeLight, c.themeDark);
}

bool MainWindow::confirmChanges(const ChangeQuestion &q, QWidget *parent)
{
    if (!q.needed()) {
        return true;
    }
    QMessageBox box(parent);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(q.title);
    box.setText(q.text);
    box.setInformativeText(q.details);
    QPushButton *go = box.addButton(q.button, QMessageBox::DestructiveRole);
    box.setDefaultButton(box.addButton(QMessageBox::Cancel));
    box.exec();
    return box.clickedButton() == go;
}

bool MainWindow::confirmBackend(const QString &to, QWidget *parent)
{
    m_backendSwitch = AppController::BackendSwitch::Finish;
    // Sessions cannot move between backends.
    const QString from = m_app->config().sessionBackend;
    if (to == from || !m_app->leavesSessions(to)) {
        return true;
    }
    QMessageBox box(parent);
    box.setIcon(QMessageBox::Question);
    box.setWindowTitle(QStringLiteral("Switch session backend"));
    box.setText(QStringLiteral("Agent sessions are still running in %1.")
                    .arg(from == QLatin1String("daemon") ? QStringLiteral("the x3ro deck daemon") : QStringLiteral("tmux")));
    box.setInformativeText(
        QStringLiteral("Let them finish: they keep running where they are until they exit, and new sessions start in the new backend.\n\n"
                       "Restart agents now: they end now and each agent continues its conversation in the new backend."));
    QPushButton *finish = box.addButton(QStringLiteral("Let running sessions finish"), QMessageBox::AcceptRole);
    QPushButton *restartNow = box.addButton(QStringLiteral("Restart agents now"), QMessageBox::DestructiveRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(finish);
    box.exec();
    if (box.clickedButton() == restartNow) {
        m_backendSwitch = AppController::BackendSwitch::Restart;
        return true;
    }
    return box.clickedButton() == finish;
}

void MainWindow::applySettings(const QJsonObject &config)
{
    QString error;
    if (!Config::writeJson(config, &error)) {
        QMessageBox::warning(this, QStringLiteral("Settings"), QStringLiteral("Could not save the settings.\n\n%1").arg(error));
        return;
    }
    m_app->reloadConfig(m_backendSwitch);
}

// The parts of a reloaded config that live in the window.
void MainWindow::applyConfig()
{
    selectTheme();
    applyShortcuts();
    TerminalHost::setScrollbackLines(m_app->config().terminalScrollback);
    TerminalHost::setCopyOnSelect(m_app->config().copyOnSelect);
}

void MainWindow::toggleVisible(const QString &token)
{
    if (isVisible() && isActiveWindow()) {
        hide();
    } else {
        reveal(token);
    }
}

void MainWindow::toggleFromTray()
{
    const bool wasActive = isActiveWindow() || (m_deactivated.isValid() && m_deactivated.elapsed() < 500);
    if (isVisible() && !isMinimized() && wasActive) {
        hide();
    } else {
        reveal();
    }
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::ActivationChange) {
        if (isActiveWindow()) {
            m_app->recheckMissing();
        } else {
            m_deactivated.start();
        }
    }
}

void MainWindow::reveal(const QString &token)
{
    WindowActivation::activate(this, token);
}

void MainWindow::saveLayout()
{
    QSettings settings;
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    for (QSplitter *sp : std::as_const(m_splitters)) {
        settings.setValue(QStringLiteral("splitter/") + sp->objectName(), sp->saveState());
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    saveLayout();
    // Closing hides to the tray so hook events and notifications keep flowing.
    // Ctrl+Q or the tray menu quits; agents keep running either way. Without
    // a tray (stock GNOME) a hidden window could not come back, so it minimizes.
    // Only the window manager's close counts: QApplication::quit() closes the
    // windows first and gives up if one stays visible.
    if (!m_quitting && event->spontaneous()) {
        if (QSystemTrayIcon::isSystemTrayAvailable()) {
            hide();
        } else {
            showMinimized();
        }
        event->ignore();
        return;
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    updateStatsVisibility();
    if (m_tray) {
        m_tray->setWindowVisible(true);
    }
}

void MainWindow::hideEvent(QHideEvent *event)
{
    QMainWindow::hideEvent(event);
    updateStatsVisibility();
    if (m_tray) {
        m_tray->setWindowVisible(false);
    }
}

void MainWindow::updateStatsVisibility()
{
    m_app->setStatsVisible(isVisible() && m_app->tab() == QLatin1String("docker"));
}

// ───────────────────────── terminals ─────────────────────────

QTabWidget *MainWindow::shellTabs(int checkout)
{
    const QString id = m_app->checkout(checkout).id;
    if (QTabWidget *t = m_shellTabs.value(id)) {
        return t;
    }
    auto *tabs = new QTabWidget(m_shellStack);
    tabs->setObjectName(QStringLiteral("shellTabs"));
    tabs->setDocumentMode(true);
    tabs->setTabsClosable(true);
    tabs->setMovable(true);
    auto *plus = new QToolButton(tabs);
    plus->setObjectName(QStringLiteral("newTab"));
    plus->setText(QStringLiteral("+"));
    plus->setToolTip(QStringLiteral("New shell (Ctrl+Alt+T)"));
    connect(plus, &QToolButton::clicked, this, [this, id] {
        if (TerminalHost *t = addShellTab(m_app->indexOf(id), shellTitle())) {
            t->focusTerminal();
        }
    });
    tabs->setCornerWidget(plus, Qt::TopRightCorner);
    connect(tabs, &QTabWidget::tabCloseRequested, this, [tabs](int i) {
        QWidget *w = tabs->widget(i);
        tabs->removeTab(i);
        w->deleteLater();
    });
    m_shellStack->addWidget(tabs);
    m_shellTabs.insert(id, tabs);
    addShellTab(checkout, shellTitle());
    return tabs;
}

TerminalHost *MainWindow::addShellTab(int checkout, const QString &title)
{
    if (!m_app->isEnabled(checkout)) {
        return nullptr;
    }
    QTabWidget *tabs = shellTabs(checkout);
    const Checkout &c = m_app->checkout(checkout);
    auto *term = TerminalHost::shell(c.cfg.path, tabs);
    const int idx = tabs->addTab(term, title);
    tabs->setCurrentIndex(idx);
    connect(term, &TerminalHost::exited, this, [this, tabs, term, id = c.id] {
        if (m_quitting) {
            return;
        }
        const int i = tabs->indexOf(term);
        if (i >= 0) {
            tabs->removeTab(i);
        }
        term->deleteLater();
        if (tabs->count() == 0) {
            addShellTab(m_app->indexOf(id), shellTitle());
        }
    });
    return term;
}

void MainWindow::runInTerminal(int checkout, const QString &title, const QString &command)
{
    if (!m_app->isEnabled(checkout)) {
        return;
    }
    m_app->setTab(QStringLiteral("docker"));
    QTabWidget *tabs = shellTabs(checkout);
    TerminalHost *target = nullptr;
    // Reuse a tab with the same title if its shell is idle, so repeated runs
    // of one quick command do not pile up tabs.
    for (int i = 0; i < tabs->count(); ++i) {
        auto *t = qobject_cast<TerminalHost *>(tabs->widget(i));
        if (t && tabs->tabText(i) == title && kShells.contains(t->foregroundProcessName())) {
            target = t;
            tabs->setCurrentIndex(i);
            break;
        }
    }
    if (!target && !(target = addShellTab(checkout, title))) {
        return;
    }
    target->sendInput(command + QLatin1Char('\n'));
    target->focusTerminal();
}

TerminalHost *MainWindow::agentTerminal(int checkout)
{
    if (checkout < 0 || checkout >= m_app->checkoutCount()) {
        return nullptr;
    }
    const QString id = m_app->checkout(checkout).id;
    if (TerminalHost *t = m_agentTerms.value(id)) {
        return t;
    }
    if (!m_app->ensureAgentSession(checkout)) {
        return nullptr;
    }
    // Both by the session's name when the terminal (re)attaches: a renamed
    // checkout's session has another one by then. The built-in terminal reads
    // the session's stream directly when the backend has one. The terminal
    // goes before its checkout does, so the checkout is always there.
    auto session = [this, id] {
        return m_app->checkout(m_app->indexOf(id)).session;
    };
    auto attach = [this, session] {
        return m_app->sessions()->attachCommand(session());
    };
    auto direct = [this, session](int rows, int cols, QObject *parent) {
        return m_app->sessions()->attachChannel(session(), rows, cols, parent);
    };
    auto *term = TerminalHost::program(attach, m_agentStack, direct);
    m_agentStack->addWidget(term);
    m_agentTerms.insert(id, term);
    // The attached client exits when the session is killed or detached: recreate
    // the session if needed and reattach.
    connect(term, &TerminalHost::exited, this, [this, term, id] {
        if (m_quitting) {
            return;
        }
        QTimer::singleShot(700, term, [this, term, id] {
            m_app->ensureAgentSession(m_app->indexOf(id));
            term->respawn();
        });
    });
    syncAccents();
    return term;
}

void MainWindow::syncCurrent()
{
    const int i = m_app->currentIndex();
    if (i >= m_app->checkoutCount()) {
        return;
    }
    const bool agents = m_app->tab() == QLatin1String("agents");
    if (!m_app->isEnabled(i)) {
        m_pages->setCurrentIndex(2);
        return;
    }
    m_pages->setCurrentIndex(agents ? 1 : 0);
    m_shellStack->setCurrentWidget(shellTabs(i));
    if (agents) {
        if (TerminalHost *t = agentTerminal(i)) {
            m_agentStack->setCurrentWidget(t);
        }
    }
}

void MainWindow::syncTab()
{
    const bool agents = m_app->tab() == QLatin1String("agents");
    syncCurrent();
    if (agents) {
        if (m_app->currentIndex() < m_app->checkoutCount()) {
            if (TerminalHost *t = m_agentTerms.value(m_app->checkout(m_app->currentIndex()).id)) {
                t->focusTerminal();
            }
        }
    }
    updateStatsVisibility();
}

void MainWindow::syncWelcome()
{
    const bool welcome = m_app->firstRun();
    if (welcome && !m_welcome) {
        m_welcome = quick(QStringLiteral("Welcome.qml"), m_frame);
        m_frame->addWidget(m_welcome);
    }
    m_frame->setCurrentWidget(welcome ? static_cast<QWidget *>(m_welcome) : m_layout);
}

void MainWindow::closeTerminals(const QString &id)
{
    // Exit handlers go first, so the agent terminal recreates nothing. Its
    // session ends with the checkout; a shell tab ends what it started.
    if (TerminalHost *t = m_agentTerms.take(id)) {
        disconnect(t, nullptr, this, nullptr);
        m_agentStack->removeWidget(t);
        delete t;
    }
    if (QTabWidget *tabs = m_shellTabs.take(id)) {
        for (int i = 0; i < tabs->count(); ++i) {
            disconnect(tabs->widget(i), nullptr, this, nullptr);
            if (auto *t = qobject_cast<TerminalHost *>(tabs->widget(i))) {
                t->terminate();
            }
        }
        m_shellStack->removeWidget(tabs);
        delete tabs;
    }
}

void MainWindow::syncAccents()
{
    for (auto it = m_agentTerms.cbegin(); it != m_agentTerms.cend(); ++it) {
        const int i = m_app->indexOf(it.key());
        const QString state = i < 0 ? QString() : m_app->checkout(i).agent.state;
        const bool attention = state == QLatin1String("permission") || state == QLatin1String("question");
        it.value()->setAccent(attention ? QStringLiteral("attention") : QString());
    }
}

void MainWindow::notify(const QVariantMap &item)
{
    if (AppController::demo()) {
        return; // the demo's items are made up
    }
    const QString kind = item.value(QStringLiteral("kind")).toString();
    if (kind == QLatin1String("done") && !m_app->config().notifyOnDone) {
        return;
    }
    const int checkout = item.value(QStringLiteral("checkout")).toInt();
    // Skip what you are already looking at.
    if (isActiveWindow() && checkout == m_app->currentIndex()) {
        return;
    }
    const QString id = item.value(QStringLiteral("id")).toString();
    Notifier::Notification n;
    const QString who = kind == QLatin1String("docker")
        ? item.value(QStringLiteral("checkoutName")).toString()
        : QStringLiteral("%1 · %2").arg(item.value(QStringLiteral("checkoutName")).toString(),
                                        item.value(QStringLiteral("agentLabel")).toString());
    n.title = QStringLiteral("%1 · %2").arg(who, item.value(QStringLiteral("title")).toString());
    n.body = item.value(QStringLiteral("detail")).toString();
    if (kind == QLatin1String("permission")) {
        n.urgency = Notifier::Urgency::Critical;
        n.actions = {{QStringLiteral("allow"), QStringLiteral("Allow")}, {QStringLiteral("deny"), QStringLiteral("Deny")}};
    }
    if (!m_notifier->isNative() && m_tray) {
        m_trayMessageItem = id;
        m_tray->showMessage(n.title, n.body);
        return;
    }
    m_notifier->show(n, id);
}

void MainWindow::onNotificationAction(const QString &id, const QString &key)
{
    const QString token = std::exchange(m_notificationToken, QString());
    if (key == Notifier::defaultAction()) {
        reveal(token);
        m_app->attentionAction(id, QStringLiteral("open"));
    } else if (key == QLatin1String("allow") || key == QLatin1String("deny")) {
        m_app->attentionAction(id, key);
    }
}
