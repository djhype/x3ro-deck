// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "AgentBus.h"
#include "CheckoutChanges.h"
#include "Config.h"
#include "ConfigWatcher.h"
#include "Dependencies.h"
#include "DockerClient.h"
#include "GitWatcher.h"
#include "Models.h"
#include "PortProbe.h"
#include "PrWatcher.h"
#include "QuickCommands.h"
#include "SessionBackend.h"
#include "TerminalSettings.h"
#include "Worktrees.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantMap>

#include <functional>

struct AgentInfo
{
    QString profile; // AgentProfile::id
    // offline | ready | working | permission | question | done
    QString state = QStringLiteral("offline");
    bool running = false;
    QDateTime runningSince;
    bool hooksSeen = false; // a hook event arrived since the agent process started
    QDateTime lastHookAt;
    QString model;
    QString sessionId;
    QDateTime startedAt;
    QDateTime since; // when `state` was entered
    int tools = 0;
    QSet<QString> files;
    QString lastTool;
    QString lastMessage;
    QString questionTitle;
    QString permTool;
    QString permDetail;
    bool permCanAlways = false;
};

struct ServiceRow
{
    QString service;
    QStringList ids;
    QStringList names;
    QString health;
    QString ports;
    QString uptime;
    double cpu = -1;
    qint64 mem = -1;
};

struct Checkout
{
    // Names the checkout inside this process, however it is renamed, moved or
    // reordered. Never used again, not even by a later run, so a stale
    // notification cannot answer for another checkout.
    QString id;
    CheckoutConfig cfg;
    QString session; // session backend name
    GitInfo git;
    QString ticket;
    QString title;
    QString project; // compose project, once docker reports one
    QList<ContainerInfo> containers;
    QList<ServiceRow> services;
    AgentInfo agent;
    PrInfo pr;
    // TCP ports processes in the checkout's folder listen on: name, port.
    QList<QPair<QString, int>> listening;
};

class AppController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentChanged)
    Q_PROPERTY(QString tab READ tab NOTIFY tabChanged)
    Q_PROPERTY(QVariantMap current READ current NOTIFY currentChanged)
    // Shortcut id → its keys as text, for the hints in the panels.
    Q_PROPERTY(QVariantMap shortcutHints READ shortcutHints NOTIFY configChanged)
    Q_PROPERTY(QVariantList quickCommands READ quickCommands NOTIFY quickCommandsChanged)
    Q_PROPERTY(QVariantList agents READ agentProfiles NOTIFY configChanged)
    Q_PROPERTY(QVariantList links READ links NOTIFY currentChanged)
    Q_PROPERTY(int containersUp READ containersUp NOTIFY totalsChanged)
    Q_PROPERTY(int containersTotal READ containersTotal NOTIFY totalsChanged)
    Q_PROPERTY(int needsYou READ needsYou NOTIFY totalsChanged)
    Q_PROPERTY(bool dockerConnected READ dockerConnected NOTIFY totalsChanged)
    Q_PROPERTY(bool railVisible READ railVisible NOTIFY railVisibleChanged)
    Q_PROPERTY(QString configError READ configError NOTIFY configChanged)
    Q_PROPERTY(QVariantList dependencies READ dependencies NOTIFY dependenciesChanged)
    // The compose command's program when it is missing: {title, hint}, or empty.
    Q_PROPERTY(QVariantMap composeMissing READ composeMissing NOTIFY dependenciesChanged)
    // No checkouts configured: the window shows the welcome screen.
    Q_PROPERTY(bool firstRun READ firstRun NOTIFY firstRunChanged)
    Q_PROPERTY(QVariantList welcomeCandidates READ welcomeCandidates NOTIFY welcomeChanged)
    Q_PROPERTY(VariantListModel *checkouts READ checkoutModel CONSTANT)
    Q_PROPERTY(VariantListModel *services READ serviceModel CONSTANT)
    Q_PROPERTY(VariantListModel *attention READ attentionModel CONSTANT)

public:
    explicit AppController(QObject *parent = nullptr);

    void start();

    int currentIndex() const { return m_current; }
    QString tab() const { return m_tab; }
    QVariantMap current() const;
    QVariantMap shortcutHints() const;
    QVariantList quickCommands() const;
    QVariantList agentProfiles() const;
    QVariantList links() const;
    int containersUp() const;
    int containersTotal() const;
    int needsYou() const { return static_cast<int>(m_attention->rowCount()); }
    bool dockerConnected() const { return s_demo || m_docker->connected(); }
    bool railVisible() const { return m_railVisible; }
    QString configError() const { return m_configError; }
    QVariantList dependencies() const;
    QVariantMap composeMissing() const { return missingNotice(QStringLiteral("compose")); }
    Dependencies *dependencyChecker() const { return m_deps; }
    bool firstRun() const { return m_checkouts.isEmpty(); }
    QVariantList welcomeCandidates() const;

    VariantListModel *checkoutModel() const { return m_checkoutModel; }
    VariantListModel *serviceModel() const { return m_serviceModel; }
    VariantListModel *attentionModel() const { return m_attention; }

    const Config &config() const { return m_config; }
    int checkoutCount() const { return static_cast<int>(m_checkouts.size()); }
    const Checkout &checkout(int i) const { return m_checkouts.at(i); }
    // Where the checkout with this Checkout::id is now, or -1.
    int indexOf(const QString &id) const;
    // What to ask before the running checkouts become `next`.
    ChangeQuestion questionFor(const QList<CheckoutConfig> &next) const;
    bool isEnabled(int i) const { return i >= 0 && i < m_checkouts.size() && m_checkouts.at(i).cfg.enabled; }
    const AgentProfile &profile(int i) const { return m_config.agent(m_checkouts.at(i).agent.profile); }
    SessionBackend *sessions() const { return m_sessions; }
    DockerClient *docker() const { return m_docker; }
    // Finds the ports processes in each checkout listen on (every 3 s once started).
    void scanListeningPorts();
    // How a change of sessionBackend treats sessions in the old backend.
    enum class BackendSwitch {
        Finish, // old sessions keep running there until they exit
        Restart, // old sessions end now; their agents continue in the new backend
    };
    // Asks before a hand edit of config.json ends running work. Without one
    // such an edit is not applied.
    void setConfirm(std::function<bool(const ChangeQuestion &)> confirm) { m_confirm = std::move(confirm); }
    // Whether switching to this backend leaves sessions behind in another.
    bool leavesSessions(const QString &to) const;
    static SessionBackend *makeBackend(const QString &kind, QObject *parent);
    // --demo: invented checkouts and states (DemoMode.h); call before construction.
    static void enableDemo() { s_demo = true; }
    static bool demo() { return s_demo; }
    static SessionBackend *createBackend(const QString &kind, QObject *parent);
    static inline const QString kLegacyBackendKey = QStringLiteral("sessions/legacyBackend");
    // The imported terminal settings. Their shell runs in new agent sessions
    // as well as in shell tabs.
    TerminalSettings *terminalSettings() const { return m_terminalSettings; }

    // The window reports whether container stats are on screen, so sampling stops when hidden.
    void setStatsVisible(bool visible);

    Q_INVOKABLE void select(int index);
    Q_INVOKABLE void setTab(const QString &tab);
    Q_INVOKABLE void toggleRail();
    Q_INVOKABLE void runQuick(const QString &key);
    Q_INVOKABLE void pinQuick(const QString &key, bool on);
    Q_INVOKABLE void hideQuick(const QString &key, bool on);
    QuickCommands *quick() const { return m_quick; }
    Q_INVOKABLE void runCompose(const QString &which);
    Q_INVOKABLE void openLink(int index);
    Q_INVOKABLE void serviceAction(int row, const QString &action);
    Q_INVOKABLE void attentionAction(const QString &id, const QString &action);
    Q_INVOKABLE void sendToAgent(const QString &text);
    Q_INVOKABLE void agentAction(const QString &action);
    // Picks the current checkout's agent profile; ignored while an agent runs there.
    Q_INVOKABLE void setAgentProfile(const QString &id);
    // Opens the settings dialog on `page` (checkouts, agents, docker or general).
    Q_INVOKABLE void openSettings(const QString &page = QString());
    // -1 means the current checkout.
    Q_INVOKABLE void openPr(int index = -1);
    Q_INVOKABLE void refreshPr();

    // Welcome screen: pick a folder, choose which of its worktrees to add, finish.
    Q_INVOKABLE void chooseWelcomeFolder();
    void setWelcomeFolder(const QString &dir);
    Q_INVOKABLE void toggleWelcomeCandidate(int index);
    Q_INVOKABLE void cancelWelcome();
    // Writes the picked checkouts to config.json and loads them.
    Q_INVOKABLE void finishWelcome();

    // Makes sure the checkout's agent session exists. Creating it switches to
    // the checkout's configured agent and, with autostartAgents, starts it.
    // A disabled checkout gets none and returns false.
    bool ensureAgentSession(int index);
    // Re-reads config.json and applies it, the checkout list included. A file
    // with anything wrong is refused: the running config stays, configError
    // says why, and it returns false. `how` matters when sessionBackend changed.
    bool reloadConfig(BackendSwitch how = BackendSwitch::Finish);
    // Looks for the external programs again, in a fresh login shell too.
    Q_INVOKABLE void recheckDependencies();
    // The same while something is missing, at a pace fit for every time the
    // user comes back to the window.
    void recheckMissing();

Q_SIGNALS:
    void currentChanged();
    void tabChanged();
    void totalsChanged();
    void railVisibleChanged();
    void runInTerminal(int checkout, const QString &title, const QString &command);
    void focusAgentTerminal(int checkout);
    void attentionRaised(const QVariantMap &item);
    void agentStateChanged(int checkout);
    // A reloaded config removed, moved or disabled the checkout. Emitted
    // before its session is killed, so the window can drop its terminals
    // without them recreating it.
    void checkoutClosing(const QString &id);
    // A reloaded config turned the checkout on or off.
    void checkoutEnabledChanged(int checkout, bool enabled);
    // Checkouts were added, removed, renamed, moved or reordered.
    void checkoutsChanged();
    void firstRunChanged();
    void configChanged();
    void quickCommandsChanged();
    void settingsRequested(const QString &page);
    void dependenciesChanged();
    void welcomeChanged();
    void welcomeFolderRequested();
    void welcomeFailed(const QString &error);

private:
    // The configured quick commands for the current checkout, its own merged over the global ones.
    QList<QuickCommand> manualQuickCommands() const;
    void sampleStats();
    void onContainers(const QList<ContainerInfo> &containers);
    void onStats(const QHash<QString, ContainerStats> &stats);
    void onHookEvent(const QJsonObject &payload);
    void onPaneCommands(const QHash<QString, QStringList> &commands);
    void onGit(const QString &key, const GitInfo &info);
    void onPr(const QString &key, const PrInfo &info);

    int checkoutForPath(const QString &path) const;

public:
    // The checkout a container belongs to, or -1 (see the definition).
    int checkoutForContainer(const ContainerInfo &ci) const;
    // Compose's default project name for a folder: its name, lowercased,
    // with only a-z, 0-9, _ and - kept.
    static QString defaultProjectName(const QString &dir);

private:
    void setAgentState(int index, const QString &state);
    Checkout makeCheckout(const CheckoutConfig &cfg) const;
    // Turns the running checkouts into the ones m_config lists.
    struct ListChange;
    ListChange applyCheckouts(const Config &prev);
    // Sessions follow their renamed checkouts, whose names may also swap.
    void renameSessions(QList<Checkout> &checkouts);
    void watchCheckout(const Checkout &c);
    // The backend whose sessions a switch to `to` leaves behind: during a
    // switch back, the ones already in `to` stay where they are.
    SessionBackend *backendLeftFor(const QString &to) const;
    // Replaces m_sessions after sessionBackend changed. Returns the ids of the
    // checkouts whose sessions it ended.
    QStringList swapBackend(const QString &from, BackendSwitch how);
    void onDependencies();
    // config.json was edited outside the app.
    void onConfigEdited();
    // Creates the session with the current profile, started as `resume` or autostart say.
    bool createAgentSession(int index, bool resume);
    // Returns whether the profile changed; useProfile() also publishes it.
    bool storeProfile(int index, const QString &id);
    void useProfile(int index, const QString &id);
    void rebuildServices(int index);
    void publishCheckouts();
    void publishServices();
    void publishAttention();
    QString expand(int index, const QString &command) const;
    QVariantMap missingNotice(const QString &dependency) const;
    static QVariantMap prNotice(const QString &problem);
    // The current profile's command, when it is missing.
    const Dependency *agentMissing(int index) const;
    int publicPort(int index, const QString &service, int containerPort) const;

    // Before m_config, which Config::load() fills it while initializing.
    QString m_configError;
    Config m_config;
    QList<Checkout> m_checkouts;
    QList<ContainerInfo> m_containers; // the last list from Docker
    int m_current = 0;
    QString m_tab = QStringLiteral("docker");
    bool m_railVisible = true;

    DockerClient *m_docker;
    AgentBus *m_bus;
    SessionBackend *m_sessions;
    TerminalSettings *m_terminalSettings;
    GitWatcher *m_git;
    PrWatcher *m_prs;
    Dependencies *m_deps;
    QuickCommands *m_quick;
    PortProbe *m_probe;
    bool m_started = false;
    ConfigWatcher *m_configFile;
    std::function<bool(const ChangeQuestion &)> m_confirm;
    bool m_confirming = false;
    // What was missing at the last look, for what waits on it.
    bool m_ghMissing = false;
    bool m_sessionsMissing = false;
    QElapsedTimer m_lastProbe;
    QList<Worktrees::Candidate> m_welcome;
    VariantListModel *m_checkoutModel;
    VariantListModel *m_serviceModel;
    VariantListModel *m_attention;

    QHash<QString, ContainerStats> m_stats;
    QHash<QString, QDateTime> m_dockerIssueSince;
    QSet<QString> m_dismissed; // attention keys
    QSet<QString> m_raised; // attention keys already announced
    QTimer m_statsTimer;
    QTimer m_portScan;
    QSet<int> m_dockerPorts;
    void probePorts();
    void seedDemo();
    static inline bool s_demo = false;
    bool m_statsVisible = false;
    bool m_panesPolled = false;
};
