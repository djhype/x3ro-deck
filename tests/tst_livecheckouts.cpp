// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

// Changes to the checkout list applied to a running AppController: add,
// remove, rename, move and reorder. Every test has its own tmux server (or,
// with X3RO_DECK_TEST_BACKEND=daemon, x3ro-deck-sessiond), config folder and
// Docker socket, so it never reaches a live instance.

#include "AgentBus.h"
#include "AppController.h"
#include "FakeEngine.h"
#include "SessionBackend.h"
#include "TestEnv.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QProcess>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

class LiveCheckoutsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init();
    void cleanup();
    void addedCheckoutStartsAtOnce();
    void removedCheckoutLeavesNothing();
    void renameKeepsTheAgent();
    void swappedNamesKeepTheirAgents();
    void renameIntoRemovedName();
    void movedCheckoutRestartsInTheNewFolder();
    void reorderDisturbsNothing();
    void removingTheCurrentCheckout();
    void removeAndDisableInOneSave();
    void refusedFilesChangeNothing();
    void backendSwitchLetsSessionsFinish();
    void backendSwitchRestartsAgents();
    void backendSwitchedBack();
    void welcomeFinishLoadsInPlace();
    void installedToolsAreFound();
    void handEditsApply();
    void brokenHandEditsWait();
    void handEditsAskBeforeEndingWork();
    void editWhileAsking();

private:
    static bool daemon() { return qEnvironmentVariable("X3RO_DECK_TEST_BACKEND") == QLatin1String("daemon"); }
    static QString backend(bool other = false) { return daemon() != other ? QStringLiteral("daemon") : QStringLiteral("tmux"); }
    // Asks one backend itself, whichever the app uses.
    static bool holds(const QString &kind, const QString &session)
    {
        const std::unique_ptr<SessionBackend> b(AppController::makeBackend(kind, nullptr));
        return b->hasSession(session);
    }
    // Resolved like the app's paths: /tmp is a link on macOS.
    QString dir(const QString &name) const { return QFileInfo(m_tmp->path()).canonicalFilePath() + QLatin1Char('/') + name; }
    QString configFile() const { return m_tmp->path() + QStringLiteral("/config/x3ro-deck/config.json"); }
    QJsonObject entry(const QString &name, const QString &folder = QString(), const QJsonObject &extra = {}) const;
    void writeRaw(const QByteArray &bytes) const;
    void writeConfig(const QJsonArray &checkouts, const QJsonObject &extra = {}) const;
    // One line per agent start: the folder it started in.
    QStringList starts() const;
    void sendHook(const QString &event, const QString &cwd) const;
    static QStringList names(const AppController &app);
    static QStringList railNames(const AppController &app);
    static QString idOf(const AppController &app, const QString &name);
    static QStringList attentionFor(const AppController &app, const QString &name);
    static int index(const AppController &app, const QString &name);
    static void startAll(AppController &app);
    static bool allRunning(const AppController &app);

    std::unique_ptr<QTemporaryDir> m_tmp;
    std::unique_ptr<FakeEngine> m_engine;
};

void LiveCheckoutsTest::init()
{
    // Short path: the sockets live here and must stay under 108 bytes.
    m_tmp = std::make_unique<QTemporaryDir>(QStringLiteral("/tmp/xdl-XXXXXX"));
    QVERIFY(m_tmp->isValid());
    QFile::setPermissions(m_tmp->path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    qputenv("XDG_RUNTIME_DIR", m_tmp->path().toLocal8Bit());
    qputenv("TMUX_TMPDIR", m_tmp->path().toLocal8Bit());
    qputenv("HOME", m_tmp->path().toLocal8Bit());
    qputenv("SHELL", "/bin/sh");
    qputenv("HISTFILE", ""); // a shell ending late would write it into the removed folder
    for (const char *name : {"X3RO_DECK_SOCKET", "X3RO_DECK_SESSIOND_SOCKET", "X3RO_DECK_INSTANCE_SOCKET", "ENV"}) {
        qunsetenv(name);
    }
    setConfigHome(m_tmp->path() + QStringLiteral("/config"));
    QVERIFY(QDir().mkpath(m_tmp->path() + QStringLiteral("/config/x3ro-deck")));
    for (const char *name : {"a", "b", "c", "d"}) {
        QVERIFY(QDir().mkpath(dir(QLatin1String(name))));
    }
    // Logs the folder it starts in, then runs until it is killed.
    QFile agent(dir(QStringLiteral("agent.sh")));
    QVERIFY(agent.open(QIODevice::WriteOnly));
    agent.write("#!/bin/sh\npwd -P >> " + m_tmp->path().toUtf8() + "/starts\necho \"$*\" >> " + m_tmp->path().toUtf8()
                + "/args\nexec sleep 300\n");
    agent.close();
    QVERIFY(agent.setPermissions(agent.permissions() | QFileDevice::ExeOwner));

    auto container = [this](const char *name) {
        return QJsonObject{{QStringLiteral("Id"), QStringLiteral("id-") + QLatin1String(name)},
                           {QStringLiteral("Names"), QJsonArray{QStringLiteral("/%1-db-1").arg(QLatin1String(name))}},
                           {QStringLiteral("State"), QStringLiteral("running")},
                           {QStringLiteral("Status"), QStringLiteral("Up 5 minutes (unhealthy)")},
                           {QStringLiteral("Labels"),
                            QJsonObject{{QStringLiteral("com.docker.compose.project"), QLatin1String(name)},
                                        {QStringLiteral("com.docker.compose.service"), QStringLiteral("db")},
                                        {QStringLiteral("com.docker.compose.project.working_dir"), dir(QLatin1String(name))}}}};
    };
    m_engine = std::make_unique<FakeEngine>(dir(QStringLiteral("docker.sock")),
                                            QJsonArray{container("a"), container("b"), container("c"), container("d")});
}

void LiveCheckoutsTest::cleanup()
{
    {
        for (const bool other : {false, true}) {
            const std::unique_ptr<SessionBackend> b(AppController::makeBackend(backend(other), nullptr));
            b->killAll();
        }
    }
    m_engine.reset();
    m_tmp.reset();
}

QJsonObject LiveCheckoutsTest::entry(const QString &name, const QString &folder, const QJsonObject &extra) const
{
    QJsonObject o{{QStringLiteral("name"), name}, {QStringLiteral("path"), dir(folder.isEmpty() ? name : folder)}};
    for (auto it = extra.begin(); it != extra.end(); ++it) {
        o.insert(it.key(), it.value());
    }
    return o;
}

void LiveCheckoutsTest::writeRaw(const QByteArray &bytes) const
{
    QFile f(configFile());
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(bytes);
}

void LiveCheckoutsTest::writeConfig(const QJsonArray &checkouts, const QJsonObject &extra) const
{
    auto agent = [this](const char *id) {
        return QJsonObject{{QStringLiteral("id"), QLatin1String(id)},
                           {QStringLiteral("kind"), QStringLiteral("custom")},
                           {QStringLiteral("command"), dir(QStringLiteral("agent.sh"))},
                           {QStringLiteral("continueArgs"), QStringLiteral("--resumed")},
                           {QStringLiteral("process"), QStringLiteral("sleep")}};
    };
    QJsonObject root{{QStringLiteral("configVersion"), 6},
                     {QStringLiteral("autostartAgents"), true},
                     {QStringLiteral("terminalSettings"), QStringLiteral("none")},
                     {QStringLiteral("dockerHost"), QStringLiteral("unix://") + dir(QStringLiteral("docker.sock"))},
                     {QStringLiteral("sessionBackend"), daemon() ? QStringLiteral("daemon") : QStringLiteral("tmux")},
                     {QStringLiteral("defaultAgent"), QStringLiteral("main")},
                     {QStringLiteral("agents"), QJsonArray{agent("main"), agent("other")}},
                     {QStringLiteral("checkouts"), checkouts}};
    for (auto it = extra.begin(); it != extra.end(); ++it) {
        root.insert(it.key(), it.value());
    }
    writeRaw(QJsonDocument(root).toJson());
}

QStringList LiveCheckoutsTest::starts() const
{
    QFile f(dir(QStringLiteral("starts")));
    QStringList out;
    if (f.open(QIODevice::ReadOnly)) {
        for (const QString &line : QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            out.append(QDir(line).dirName());
        }
    }
    out.sort();
    return out;
}

void LiveCheckoutsTest::sendHook(const QString &event, const QString &cwd) const
{
    QLocalSocket sock;
    sock.connectToServer(AgentBus::socketPath());
    QVERIFY(sock.waitForConnected(2000));
    sock.write(QJsonDocument(QJsonObject{{QStringLiteral("hook_event_name"), event},
                                         {QStringLiteral("cwd"), cwd},
                                         {QStringLiteral("tool_name"), QStringLiteral("Bash")},
                                         {QStringLiteral("tool_input"), QJsonObject{{QStringLiteral("command"), QStringLiteral("ls")}}}})
                   .toJson(QJsonDocument::Compact));
    QVERIFY(sock.waitForBytesWritten(2000));
    sock.disconnectFromServer();
}

QStringList LiveCheckoutsTest::names(const AppController &app)
{
    QStringList out;
    for (int i = 0; i < app.checkoutCount(); ++i) {
        out.append(app.checkout(i).cfg.name);
    }
    return out;
}

QStringList LiveCheckoutsTest::railNames(const AppController &app)
{
    QStringList out;
    for (int i = 0; i < app.checkoutModel()->rowCount(); ++i) {
        out.append(app.checkoutModel()->row(i).value(QStringLiteral("name")).toString());
    }
    return out;
}

QString LiveCheckoutsTest::idOf(const AppController &app, const QString &name)
{
    return app.checkoutModel()->row(index(app, name)).value(QStringLiteral("id")).toString();
}

QStringList LiveCheckoutsTest::attentionFor(const AppController &app, const QString &name)
{
    QStringList kinds;
    for (int i = 0; i < app.attentionModel()->rowCount(); ++i) {
        const QVariantMap row = app.attentionModel()->row(i);
        if (row.value(QStringLiteral("checkoutName")) == name) {
            kinds.append(row.value(QStringLiteral("kind")).toString());
        }
    }
    kinds.sort();
    return kinds;
}

int LiveCheckoutsTest::index(const AppController &app, const QString &name)
{
    return static_cast<int>(names(app).indexOf(name));
}

void LiveCheckoutsTest::startAll(AppController &app)
{
    for (int i = 0; i < app.checkoutCount(); ++i) {
        app.ensureAgentSession(i);
    }
    app.start();
}

bool LiveCheckoutsTest::allRunning(const AppController &app)
{
    for (int i = 0; i < app.checkoutCount(); ++i) {
        if (!app.checkout(i).agent.running) {
            return false;
        }
    }
    return app.checkoutCount() > 0;
}

void LiveCheckoutsTest::addedCheckoutStartsAtOnce()
{
    writeConfig({entry(QStringLiteral("a"))});
    QFile make(dir(QStringLiteral("b/Makefile")));
    QVERIFY(make.open(QIODevice::WriteOnly));
    make.write("lint:\n\techo\n");
    make.close();
    QProcess git;
    git.setWorkingDirectory(dir(QStringLiteral("b")));
    git.start(
        QStringLiteral("sh"),
        {QStringLiteral("-c"),
         QStringLiteral("git init -q -b topic && git -c user.name=t -c user.email=t@example.invalid commit -q --allow-empty -m first")});
    QVERIFY(git.waitForFinished(10000) && git.exitCode() == 0);

    AppController app;
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(app.dockerConnected(), 5000);

    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b"))});
    QVERIFY(app.reloadConfig());
    QCOMPARE(railNames(app), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
    QCOMPARE(app.currentIndex(), 0);
    QCOMPARE(app.checkout(1).containers.size(), 1);
    QCOMPARE(attentionFor(app, QStringLiteral("b")), QStringList{QStringLiteral("docker")});
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    QCOMPARE(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
    QTRY_COMPARE_WITH_TIMEOUT(app.checkout(1).git.branch, QStringLiteral("topic"), 5000);
    app.select(1);
    const QVariantList quick = app.quickCommands();
    QVERIFY(std::any_of(quick.cbegin(), quick.cend(),
                        [](const QVariant &q) { return q.toMap().value(QStringLiteral("label")) == QLatin1String("lint"); }));
    sendHook(QStringLiteral("PermissionRequest"), dir(QStringLiteral("b")));
    QTRY_COMPARE_WITH_TIMEOUT(app.checkout(1).agent.state, QStringLiteral("permission"), 5000);

    // Without autostart the session waits at a prompt.
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b")), entry(QStringLiteral("c"))},
                {{QStringLiteral("autostartAgents"), false}});
    QVERIFY(app.reloadConfig());
    QVERIFY(app.sessions()->hasSession(app.checkout(2).session));
    QTest::qWait(500);
    QCOMPARE(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
}

void LiveCheckoutsTest::removedCheckoutLeavesNothing()
{
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b"))});
    AppController app;
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    QTRY_COMPARE_WITH_TIMEOUT(app.checkout(1).containers.size(), 1, 5000);
    sendHook(QStringLiteral("PermissionRequest"), dir(QStringLiteral("b")));
    QTRY_COMPARE_WITH_TIMEOUT(attentionFor(app, QStringLiteral("b")).size(), 2, 5000);
    const QString session = app.checkout(1).session;
    const QString id = idOf(app, QStringLiteral("b"));

    QSignalSpy closing(&app, SIGNAL(checkoutClosing(QString)));
    writeConfig({entry(QStringLiteral("a"))});
    QVERIFY(app.reloadConfig());
    QCOMPARE(closing.size(), 1);
    QCOMPARE(closing.first().first().toString(), id);
    QCOMPARE(railNames(app), QStringList{QStringLiteral("a")});
    QVERIFY(!app.sessions()->hasSession(session));
    QCOMPARE(attentionFor(app, QStringLiteral("b")), QStringList{});
    QCOMPARE(app.containersTotal(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(m_engine->requests.contains(QStringLiteral("POST /containers/id-b/stop?t=5 HTTP/1.0")), 5000);
    QVERIFY(!m_engine->requests.contains(QStringLiteral("POST /containers/id-a/stop?t=5 HTTP/1.0")));

    // Hooks from its folder no longer belong to anyone.
    sendHook(QStringLiteral("PermissionRequest"), dir(QStringLiteral("b")));
    QTest::qWait(300);
    QCOMPARE(attentionFor(app, QStringLiteral("b")), QStringList{});
    QVERIFY(app.checkout(0).agent.running);
    QCOMPARE(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));

    // Added again it is a new checkout, not the old one back.
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b"))});
    QVERIFY(app.reloadConfig());
    QVERIFY(idOf(app, QStringLiteral("b")) != id);
}

void LiveCheckoutsTest::renameKeepsTheAgent()
{
    writeConfig(
        {entry(QStringLiteral("a")), entry(QStringLiteral("b"))},
        {{QStringLiteral("quickCommands"),
          QJsonArray{QJsonObject{{QStringLiteral("label"), QStringLiteral("Seed")}, {QStringLiteral("command"), QStringLiteral("x")}},
                     QJsonObject{{QStringLiteral("label"), QStringLiteral("Hide")}, {QStringLiteral("command"), QStringLiteral("y")}}}}});
    QSettings().setValue(QStringLiteral("agents/b"), QStringLiteral("other"));
    AppController app;
    QCOMPARE(app.profile(1).id, QStringLiteral("other"));
    // The session exists already, so it keeps the picked agent.
    QVERIFY(app.sessions()->createSession(QStringLiteral("b"), dir(QStringLiteral("b")), dir(QStringLiteral("agent.sh"))));
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    app.select(1);
    app.pinQuick(QStringLiteral("Manual:Seed"), true);
    app.hideQuick(QStringLiteral("Manual:Hide"), true);
    sendHook(QStringLiteral("PermissionRequest"), dir(QStringLiteral("b")));
    QTRY_COMPARE_WITH_TIMEOUT(app.checkout(1).agent.state, QStringLiteral("permission"), 5000);
    const QString id = idOf(app, QStringLiteral("b"));
    const QDateTime since = app.checkout(1).agent.since;

    QSignalSpy closing(&app, SIGNAL(checkoutClosing(QString)));
    QSignalSpy raised(&app, &AppController::attentionRaised);
    QSignalSpy states(&app, &AppController::agentStateChanged);
    QJsonObject root = QJsonDocument::fromJson([this] {
                           QFile f(configFile());
                           return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
                       }())
                           .object();
    root.insert(QStringLiteral("checkouts"), QJsonArray{entry(QStringLiteral("a")), entry(QStringLiteral("bee.2"), QStringLiteral("b"))});
    writeRaw(QJsonDocument(root).toJson());
    QVERIFY(app.reloadConfig());

    QCOMPARE(railNames(app), (QStringList{QStringLiteral("a"), QStringLiteral("bee.2")}));
    QCOMPARE(idOf(app, QStringLiteral("bee.2")), id);
    QCOMPARE(app.currentIndex(), 1);
    QCOMPARE(app.checkout(1).session, QStringLiteral("bee_2"));
    QVERIFY(app.sessions()->hasSession(QStringLiteral("bee_2")));
    QVERIFY(!app.sessions()->hasSession(QStringLiteral("b")));
    QCOMPARE(app.profile(1).id, QStringLiteral("other"));
    QCOMPARE(QSettings().value(QStringLiteral("agents/bee.2")).toString(), QStringLiteral("other"));
    QVERIFY(!QSettings().contains(QStringLiteral("agents/b")));
    const QVariantList quick = app.quickCommands();
    QCOMPARE(quick.first().toMap().value(QStringLiteral("label")).toString(), QStringLiteral("Seed"));
    QVERIFY(quick.first().toMap().value(QStringLiteral("pinned")).toBool());
    QVERIFY(quick.at(1).toMap().value(QStringLiteral("hidden")).toBool());

    // Two more polls: the agent never looks gone, and its prompt stays.
    QTest::qWait(6500);
    QVERIFY(app.checkout(1).agent.running);
    QCOMPARE(app.checkout(1).agent.state, QStringLiteral("permission"));
    QCOMPARE(app.checkout(1).agent.since, since);
    QCOMPARE(attentionFor(app, QStringLiteral("bee.2")), (QStringList{QStringLiteral("docker"), QStringLiteral("permission")}));
    QCOMPARE(states.size(), 0);
    QCOMPARE(raised.size(), 0);
    QCOMPARE(closing.size(), 0);
    QCOMPARE(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
}

void LiveCheckoutsTest::swappedNamesKeepTheirAgents()
{
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b"))});
    QSettings().setValue(QStringLiteral("quick/a/pinned"), QStringList{QStringLiteral("Manual:A")});
    AppController app;
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    const QString idA = idOf(app, QStringLiteral("a"));
    const QString idB = idOf(app, QStringLiteral("b"));

    writeConfig({entry(QStringLiteral("b"), QStringLiteral("a")), entry(QStringLiteral("a"), QStringLiteral("b"))});
    QVERIFY(app.reloadConfig());
    QCOMPARE(idOf(app, QStringLiteral("b")), idA);
    QCOMPARE(idOf(app, QStringLiteral("a")), idB);
    // Each session still sits in its checkout's folder.
    QCOMPARE(app.sessions()->sessionsIn(dir(QStringLiteral("a"))), QStringList{QStringLiteral("b")});
    QCOMPARE(app.sessions()->sessionsIn(dir(QStringLiteral("b"))), QStringList{QStringLiteral("a")});
    QCOMPARE(QSettings().value(QStringLiteral("quick/b/pinned")).toStringList(), QStringList{QStringLiteral("Manual:A")});
    QVERIFY(!QSettings().contains(QStringLiteral("quick/a/pinned")));
    QCOMPARE(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
}

void LiveCheckoutsTest::renameIntoRemovedName()
{
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b"))});
    AppController app;
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    const QString idA = idOf(app, QStringLiteral("a"));

    writeConfig({entry(QStringLiteral("b"), QStringLiteral("a"))});
    QVERIFY(app.reloadConfig());
    QCOMPARE(names(app), QStringList{QStringLiteral("b")});
    QCOMPARE(idOf(app, QStringLiteral("b")), idA);
    QCOMPARE(app.sessions()->sessionsIn(dir(QStringLiteral("a"))), QStringList{QStringLiteral("b")});
    QCOMPARE(app.sessions()->sessionsIn(dir(QStringLiteral("b"))), QStringList{});
    QCOMPARE(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
}

void LiveCheckoutsTest::movedCheckoutRestartsInTheNewFolder()
{
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b"))});
    QSettings().setValue(QStringLiteral("agents/b"), QStringLiteral("other"));
    AppController app;
    QVERIFY(app.sessions()->createSession(QStringLiteral("b"), dir(QStringLiteral("b")), dir(QStringLiteral("agent.sh"))));
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    QTRY_COMPARE_WITH_TIMEOUT(app.checkout(1).containers.size(), 1, 5000);
    const QString id = idOf(app, QStringLiteral("b"));

    QSignalSpy closing(&app, SIGNAL(checkoutClosing(QString)));
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b"), QStringLiteral("d"))});
    QVERIFY(app.reloadConfig());
    QCOMPARE(closing.size(), 1);
    QCOMPARE(closing.first().first().toString(), id);
    QCOMPARE(idOf(app, QStringLiteral("b")), id);
    QCOMPARE(app.sessions()->sessionsIn(dir(QStringLiteral("b"))), QStringList{});
    QCOMPARE(app.sessions()->sessionsIn(dir(QStringLiteral("d"))), QStringList{QStringLiteral("b")});
    QCOMPARE(app.profile(1).id, QStringLiteral("other"));
    // The new folder's containers, while the old folder's keep running.
    QCOMPARE(app.checkout(1).containers.size(), 1);
    QCOMPARE(app.checkout(1).containers.first().id, QStringLiteral("id-d"));
    QTRY_COMPARE_WITH_TIMEOUT(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("d")}), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    for (const QString &r : std::as_const(m_engine->requests)) {
        QVERIFY2(!r.contains(QStringLiteral("/stop")), qPrintable(r));
    }
}

void LiveCheckoutsTest::reorderDisturbsNothing()
{
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b")), entry(QStringLiteral("c"))});
    AppController app;
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    app.select(1);
    sendHook(QStringLiteral("PermissionRequest"), dir(QStringLiteral("c")));
    QTRY_COMPARE_WITH_TIMEOUT(app.checkout(2).agent.state, QStringLiteral("permission"), 5000);

    QSignalSpy closing(&app, SIGNAL(checkoutClosing(QString)));
    QSignalSpy states(&app, &AppController::agentStateChanged);
    QSignalSpy listed(&app, SIGNAL(checkoutsChanged()));
    writeConfig({entry(QStringLiteral("c")), entry(QStringLiteral("a")), entry(QStringLiteral("b"))});
    QVERIFY(app.reloadConfig());
    QCOMPARE(railNames(app), (QStringList{QStringLiteral("c"), QStringLiteral("a"), QStringLiteral("b")}));
    QCOMPARE(listed.size(), 1);
    // The selection follows the checkout, not the row.
    QCOMPARE(app.currentIndex(), 2);
    QCOMPARE(app.current().value(QStringLiteral("name")).toString(), QStringLiteral("b"));
    // The prompt points at the checkout's new row.
    for (int i = 0; i < app.attentionModel()->rowCount(); ++i) {
        const QVariantMap row = app.attentionModel()->row(i);
        QCOMPARE(names(app).at(row.value(QStringLiteral("checkout")).toInt()), row.value(QStringLiteral("checkoutName")).toString());
    }
    QTest::qWait(3500);
    QVERIFY(allRunning(app));
    QCOMPARE(states.size(), 0);
    QCOMPARE(closing.size(), 0);
    QCOMPARE(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}));

    // Saving something else is no change to the list.
    QVERIFY(app.reloadConfig());
    QCOMPARE(listed.size(), 1);
}

void LiveCheckoutsTest::removingTheCurrentCheckout()
{
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b")), entry(QStringLiteral("c"))},
                {{QStringLiteral("autostartAgents"), false}});
    AppController app;
    startAll(app);
    app.setStatsVisible(true);
    app.select(1);
    // The next one down takes its place.
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("c"))});
    QVERIFY(app.reloadConfig());
    QCOMPARE(app.current().value(QStringLiteral("name")).toString(), QStringLiteral("c"));
    QCOMPARE(app.checkoutModel()->row(1).value(QStringLiteral("selected")).toBool(), true);
    // At the end of the list, the one above.
    writeConfig({entry(QStringLiteral("a"))});
    QVERIFY(app.reloadConfig());
    QCOMPARE(app.current().value(QStringLiteral("name")).toString(), QStringLiteral("a"));

    // The last one: back to the welcome screen, with nothing left to act on.
    QVERIFY(!app.firstRun());
    QSignalSpy first(&app, SIGNAL(firstRunChanged()));
    writeConfig({});
    QVERIFY(app.reloadConfig());
    QCOMPARE(first.size(), 1);
    QVERIFY(app.firstRun());
    QCOMPARE(app.checkoutCount(), 0);
    QCOMPARE(app.currentIndex(), 0);
    QVERIFY(app.current().isEmpty());
    app.runCompose(QStringLiteral("up"));
    app.agentAction(QStringLiteral("start"));
    app.setAgentProfile(QStringLiteral("other"));
    app.openPr();
    app.refreshPr();
    QTest::qWait(5500); // stats timer and pane polls over an empty list

    writeConfig({entry(QStringLiteral("d"))});
    QVERIFY(app.reloadConfig());
    QCOMPARE(first.size(), 2);
    QVERIFY(!app.firstRun());
    QCOMPARE(app.current().value(QStringLiteral("name")).toString(), QStringLiteral("d"));
    QVERIFY(app.sessions()->hasSession(QStringLiteral("d")));
}

void LiveCheckoutsTest::removeAndDisableInOneSave()
{
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b")), entry(QStringLiteral("c"))});
    AppController app;
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    QSignalSpy toggled(&app, &AppController::checkoutEnabledChanged);
    QSignalSpy closing(&app, SIGNAL(checkoutClosing(QString)));

    // a goes, c is disabled and moves up, b is left alone.
    writeConfig({entry(QStringLiteral("c"), QString(), {{QStringLiteral("enabled"), false}}), entry(QStringLiteral("b"))});
    QVERIFY(app.reloadConfig());
    QCOMPARE(closing.size(), 2);
    QCOMPARE(toggled.size(), 1);
    QCOMPARE(names(app).at(toggled.first().at(0).toInt()), QStringLiteral("c"));
    QVERIFY(!app.sessions()->hasSession(QStringLiteral("a")));
    QVERIFY(!app.sessions()->hasSession(QStringLiteral("c")));
    QCOMPARE(app.checkout(0).agent.state, QStringLiteral("offline"));
    QVERIFY(app.checkout(1).agent.running);
    QCOMPARE(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}));
}

void LiveCheckoutsTest::refusedFilesChangeNothing()
{
    const QJsonArray good{entry(QStringLiteral("a")), entry(QStringLiteral("b"))};
    writeConfig(good);
    AppController app;
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    QSignalSpy closing(&app, SIGNAL(checkoutClosing(QString)));

    auto refused = [&](const char *what) {
        const bool ok
            = !app.reloadConfig() && !app.configError().isEmpty() && app.checkoutCount() == 2 && app.profile(0).id == QLatin1String("main");
        if (!ok) {
            qWarning("%s: error \"%s\", %d checkouts", what, qPrintable(app.configError()), app.checkoutCount());
        }
        return ok;
    };
    writeRaw("{ \"checkouts\": [");
    QVERIFY(refused("half-written"));
    QVERIFY(!app.configError().contains(QStringLiteral("using defaults")));
    writeRaw("");
    QVERIFY(refused("empty"));
    writeConfig({}, {{QStringLiteral("configVersion"), 999}});
    QVERIFY(refused("newer version"));
    QVERIFY(app.configError().contains(QStringLiteral("newer")));
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("a"), QStringLiteral("b"))});
    QVERIFY(refused("duplicate name"));
    writeConfig({entry(QStringLiteral("a")), QJsonObject{{QStringLiteral("name"), QStringLiteral("b")}}});
    QVERIFY(refused("no folder"));
    writeConfig({entry(QStringLiteral("a")), QJsonObject{{QStringLiteral("path"), dir(QStringLiteral("b"))}}});
    QVERIFY(refused("no name"));
    writeConfig({}, {{QStringLiteral("checkouts"), QStringLiteral("a, b")}});
    QVERIFY(refused("checkouts not a list"));
    // A deleted file is no request to remove everything, and is not written anew.
    QVERIFY(QFile::remove(configFile()));
    QVERIFY(refused("deleted"));
    QVERIFY(!QFile::exists(configFile()));

    // Fixed: the warning goes, and nothing was ever interrupted.
    writeConfig(good);
    QVERIFY(app.reloadConfig());
    QCOMPARE(app.configError(), QString());
    QCOMPARE(closing.size(), 0);
    QVERIFY(allRunning(app));
    QCOMPARE(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
}

// Sessions stay in the old backend until they exit; new ones start in the new.
void LiveCheckoutsTest::backendSwitchLetsSessionsFinish()
{
    writeConfig({entry(QStringLiteral("a"))});
    AppController app;
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    QSignalSpy states(&app, &AppController::agentStateChanged);

    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b"))}, {{QStringLiteral("sessionBackend"), backend(true)}});
    QVERIFY(app.reloadConfig());
    QVERIFY(holds(backend(), QStringLiteral("a")));
    QVERIFY(!holds(backend(true), QStringLiteral("a")));
    QVERIFY(holds(backend(true), QStringLiteral("b")));
    QVERIFY(!holds(backend(), QStringLiteral("b")));
    // The old backend's agent never looks gone while the two are merged.
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    QTest::qWait(3500);
    QVERIFY(allRunning(app));
    for (const QList<QVariant> &s : std::as_const(states)) {
        QCOMPARE(s.first().toInt(), 1);
    }
    QCOMPARE(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));

    // The old session ends: the checkout's next one is in the new backend.
    app.sessions()->killSession(QStringLiteral("a"));
    QTRY_VERIFY_WITH_TIMEOUT(!QSettings().contains(AppController::kLegacyBackendKey), 10000);
    QVERIFY(app.ensureAgentSession(0));
    QVERIFY(holds(backend(true), QStringLiteral("a")));
}

void LiveCheckoutsTest::backendSwitchRestartsAgents()
{
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b"))});
    AppController app;
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    sendHook(QStringLiteral("PermissionRequest"), dir(QStringLiteral("a")));
    QTRY_COMPARE_WITH_TIMEOUT(app.checkout(0).agent.state, QStringLiteral("permission"), 5000);

    // Renamed in the same save: the agent resumes under the new name. No
    // autostart, so only the resume starts anything.
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("bee"), QStringLiteral("b"))},
                {{QStringLiteral("sessionBackend"), backend(true)}, {QStringLiteral("autostartAgents"), false}});
    QVERIFY(app.reloadConfig(AppController::BackendSwitch::Restart));
    // The old prompt went with its session.
    QCOMPARE(app.checkout(0).agent.state, QStringLiteral("offline"));
    for (const QString &s : {QStringLiteral("a"), QStringLiteral("bee")}) {
        QVERIFY(!holds(backend(), s));
        QVERIFY(holds(backend(true), s));
    }
    QTRY_COMPARE_WITH_TIMEOUT(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("b")}),
                              10000);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    // Each picked up its conversation.
    QFile args(dir(QStringLiteral("args")));
    QVERIFY(args.open(QIODevice::ReadOnly));
    QCOMPARE(args.readAll().count("--resumed"), 2);
    QVERIFY(!QSettings().contains(AppController::kLegacyBackendKey));
}

// Back again before the old sessions finished: both backends' sessions carry on.
void LiveCheckoutsTest::backendSwitchedBack()
{
    writeConfig({entry(QStringLiteral("a"))});
    AppController app;
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    const QJsonArray both{entry(QStringLiteral("a")), entry(QStringLiteral("b"))};
    writeConfig(both, {{QStringLiteral("sessionBackend"), backend(true)}});
    QVERIFY(app.reloadConfig());
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    QVERIFY(app.leavesSessions(backend()));

    writeConfig(both);
    QVERIFY(app.reloadConfig());
    QTest::qWait(3500);
    QVERIFY(allRunning(app));
    QVERIFY(holds(backend(), QStringLiteral("a")));
    QVERIFY(holds(backend(true), QStringLiteral("b")));
    QCOMPARE(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));

    // Restart now ends only what is still in the backend being left.
    writeConfig(both, {{QStringLiteral("sessionBackend"), backend(true)}});
    QVERIFY(app.reloadConfig(AppController::BackendSwitch::Restart));
    QTRY_COMPARE_WITH_TIMEOUT(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("a"), QStringLiteral("b")}), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    QVERIFY(!holds(backend(), QStringLiteral("a")));
}

void LiveCheckoutsTest::welcomeFinishLoadsInPlace()
{
    writeConfig({});
    AppController app;
    startAll(app);
    QVERIFY(app.firstRun());
    app.setWelcomeFolder(dir(QStringLiteral("a")));
    QCOMPARE(app.welcomeCandidates().size(), 1);
    QSignalSpy first(&app, &AppController::firstRunChanged);
    app.finishWelcome();
    QCOMPARE(first.size(), 1);
    QCOMPARE(railNames(app), QStringList{QStringLiteral("a")});
    QVERIFY(app.welcomeCandidates().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
}

// Tools that appear while the app runs, and the ones waiting for them.
void LiveCheckoutsTest::installedToolsAreFound()
{
    auto script = [this](const QString &name, const QByteArray &body) {
        QFile f(dir(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("#!/bin/sh\n" + body);
        f.close();
        QVERIFY(f.setPermissions(f.permissions() | QFileDevice::ExeOwner));
    };
    // A PATH of our own, whatever this machine has installed.
    QVERIFY(QDir().mkpath(dir(QStringLiteral("bin"))));
    for (const char *tool : {"sh", "git", "sleep", "tmux"}) {
        const QString real = QStandardPaths::findExecutable(QLatin1String(tool));
        QVERIFY2(!real.isEmpty(), tool);
        QVERIFY(QFile::link(real, dir(QStringLiteral("bin/") + QLatin1String(tool))));
    }
    script(QStringLiteral("shell"),
           "case \"$*\" in *X3RO_DECK_PATH*) printf '__X3RO_DECK_PATH__%s__X3RO_DECK_PATH__' \"$PATH\"; exit;; esac\nexec /bin/sh\n");
    const QByteArray path = qgetenv("PATH");
    const auto restore = qScopeGuard([&path] { qputenv("PATH", path); });
    qputenv("PATH", dir(QStringLiteral("bin")).toLocal8Bit());
    qputenv("SHELL", dir(QStringLiteral("shell")).toLocal8Bit());

    QProcess git;
    git.setWorkingDirectory(dir(QStringLiteral("a")));
    git.start(QStringLiteral("sh"),
              {QStringLiteral("-c"),
               QStringLiteral("git init -q -b topic && git remote add origin https://github.com/o/r && "
                              "git -c user.name=t -c user.email=t@example.invalid commit -q --allow-empty -m first")});
    QVERIFY(git.waitForFinished(10000) && git.exitCode() == 0);

    writeConfig({entry(QStringLiteral("a"))}, {{QStringLiteral("autostartAgents"), false}});
    AppController app;
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(!app.composeMissing().isEmpty(), 5000);
    QCOMPARE(app.composeMissing().value(QStringLiteral("action")).toString(), QStringLiteral("Check again"));
    QTRY_COMPARE_WITH_TIMEOUT(app.checkout(0).pr.problem, QStringLiteral("gh-missing"), 5000);

    script(QStringLiteral("bin/docker"), "");
    script(QStringLiteral("bin/gh"),
           "case \"$1 $2\" in 'pr view') echo '{\"number\":7,\"state\":\"OPEN\"}';; 'repo view') echo main;; esac\n");
    app.recheckDependencies();
    QTRY_VERIFY_WITH_TIMEOUT(app.composeMissing().isEmpty(), 5000);
    // Pull requests come back by themselves.
    QTRY_COMPARE_WITH_TIMEOUT(app.checkout(0).pr.number, 7, 5000);
}

// No reloadConfig() here: the app notices the file itself.
void LiveCheckoutsTest::handEditsApply()
{
    writeConfig({entry(QStringLiteral("a"))});
    AppController app;
    int asked = 0;
    app.setConfirm([&asked](const ChangeQuestion &) { return ++asked < 0; });
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);

    // Written in place.
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b"))});
    QTRY_COMPARE_WITH_TIMEOUT(railNames(app), (QStringList{QStringLiteral("a"), QStringLiteral("b")}), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);

    // Replaced by a new file, as most editors save, twice in a row.
    for (const QString &name : {QStringLiteral("bee"), QStringLiteral("bay")}) {
        const QString real = configFile();
        QVERIFY(QFile::rename(real, real + QStringLiteral("~")));
        writeConfig({entry(name, QStringLiteral("b")), entry(QStringLiteral("a"))});
        QVERIFY(QFile::remove(real + QStringLiteral("~")));
        QTRY_COMPARE_WITH_TIMEOUT(railNames(app), (QStringList{name, QStringLiteral("a")}), 5000);
    }
    QCOMPARE(asked, 0);
    QCOMPARE(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));

    // What the app loaded itself is not loaded again.
    QTest::qWait(500);
    QSignalSpy loaded(&app, &AppController::configChanged);
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("bay"), QStringLiteral("b"))});
    QVERIFY(app.reloadConfig());
    QTest::qWait(700);
    QCOMPARE(loaded.size(), 1);
}

void LiveCheckoutsTest::brokenHandEditsWait()
{
    writeConfig({entry(QStringLiteral("a"))});
    AppController app;
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    QSignalSpy closing(&app, &AppController::checkoutClosing);

    writeRaw("{ \"checkouts\": [");
    QTRY_VERIFY_WITH_TIMEOUT(!app.configError().isEmpty(), 5000);
    writeConfig({}, {{QStringLiteral("configVersion"), 999}});
    QTRY_VERIFY_WITH_TIMEOUT(app.configError().contains(QStringLiteral("newer")), 5000);
    QVERIFY(QFile::remove(configFile()));
    QTRY_VERIFY_WITH_TIMEOUT(!app.configError().contains(QStringLiteral("newer")), 5000);
    QVERIFY(!app.configError().isEmpty());
    QCOMPARE(railNames(app), QStringList{QStringLiteral("a")});

    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b"))});
    QTRY_COMPARE_WITH_TIMEOUT(app.checkoutCount(), 2, 5000);
    QCOMPARE(app.configError(), QString());
    QCOMPARE(closing.size(), 0);
}

void LiveCheckoutsTest::handEditsAskBeforeEndingWork()
{
    const QJsonArray both{entry(QStringLiteral("a")), entry(QStringLiteral("b"))};
    writeConfig(both);
    AppController app;
    QStringList asked;
    bool yes = false;
    app.setConfirm([&](const ChangeQuestion &q) {
        asked.append(q.text);
        return yes;
    });
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);

    // Declined: the file stays as edited, the work goes on, the rail says why.
    writeConfig({entry(QStringLiteral("a"))});
    QTRY_COMPARE_WITH_TIMEOUT(asked, QStringList{QStringLiteral("Remove b?")}, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(app.configError().contains(QStringLiteral("not applied")), 5000);
    QCOMPARE(app.checkoutCount(), 2);
    QVERIFY(app.sessions()->hasSession(QStringLiteral("b")));
    QTest::qWait(700);
    QCOMPARE(asked.size(), 1); // once per edit

    // Undone in the file: nothing to ask, and the warning goes.
    writeConfig(both);
    QTRY_COMPARE_WITH_TIMEOUT(app.configError(), QString(), 5000);
    QCOMPARE(asked.size(), 1);
    QCOMPARE(starts(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));

    yes = true;
    writeConfig({entry(QStringLiteral("a"))});
    QTRY_COMPARE_WITH_TIMEOUT(app.checkoutCount(), 1, 5000);
    QCOMPARE(asked.size(), 2);
    QCOMPARE(app.configError(), QString());
    QVERIFY(!app.sessions()->hasSession(QStringLiteral("b")));
}

// A yes counts only for what the question showed.
void LiveCheckoutsTest::editWhileAsking()
{
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b")), entry(QStringLiteral("c"))});
    AppController app;
    QStringList asked;
    app.setConfirm([&](const ChangeQuestion &q) {
        asked.append(q.text);
        if (asked.size() > 1) {
            return false;
        }
        writeConfig({entry(QStringLiteral("a"))});
        QTest::qWait(700); // the box is open; the watcher reports the second edit
        return true;
    });
    startAll(app);
    QTRY_VERIFY_WITH_TIMEOUT(allRunning(app), 10000);
    writeConfig({entry(QStringLiteral("a")), entry(QStringLiteral("b"))});
    QTRY_COMPARE_WITH_TIMEOUT(asked.size(), 2, 5000);
    QTest::qWait(300);
    QVERIFY(asked.at(0) != asked.at(1));
    QCOMPARE(app.checkoutCount(), 3);
}

QTEST_MAIN(LiveCheckoutsTest)
#include "tst_livecheckouts.moc"
