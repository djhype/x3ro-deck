// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

// The window's terminals while the checkout list changes under them, and the
// Settings dialog's way there. Runs both session backends like
// tst_livecheckouts, with everything private to each test.

#include "AppController.h"
#include "FakeEngine.h"
#include "MainWindow.h"
#include "SessionBackend.h"
#include "SettingsDialog.h"
#include "TerminalChannel.h"
#include "TerminalHost.h"
#include "TerminalScreen.h"
#include "TerminalView.h"
#include "TestEnv.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QListWidget>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QQuickWidget>
#include <QRadioButton>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <memory>

class MainWindowTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init();
    void cleanup();
    void otherCheckoutsKeepTheirTerminals();
    void renamedAgentTerminalReattaches();
    void movedCheckoutOpensInTheNewFolder();
    void lastRemovalShowsTheWelcomeScreen();
    void settingsAskBeforeRemoving();
    void settingsSwitchTheBackend();
    void welcomeFinishShowsTheLayout();
    void handEditAsksInTheWindow();
    void settingsAskBeforeOverwritingAnEdit();

private:
    static bool daemon() { return qEnvironmentVariable("X3RO_DECK_TEST_BACKEND") == QLatin1String("daemon"); }
    QString dir(const QString &name) const { return m_tmp->path() + QLatin1Char('/') + name; }
    static QJsonObject entry(const QString &name, const QString &path)
    {
        return {{QStringLiteral("name"), name}, {QStringLiteral("path"), path}};
    }
    void writeConfig(const QJsonArray &checkouts) const;
    void open(const QJsonArray &checkouts);
    // The terminal on show in the shell or agent stack.
    TerminalHost *shell() const;
    TerminalHost *agent() const;
    static bool shows(TerminalHost *host, const QString &text);
    // Answers the next message box with the button of this text.
    void answer(const QString &button, int tries = 100);

    std::unique_ptr<QTemporaryDir> m_tmp;
    std::unique_ptr<FakeEngine> m_engine;
    std::unique_ptr<AppController> m_app;
    std::unique_ptr<MainWindow> m_window;
    QStringList m_asked;
};

void MainWindowTest::init()
{
    m_tmp = std::make_unique<QTemporaryDir>(QStringLiteral("/tmp/xdw-XXXXXX"));
    QVERIFY(m_tmp->isValid());
    QFile::setPermissions(m_tmp->path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    qputenv("XDG_RUNTIME_DIR", m_tmp->path().toLocal8Bit());
    qputenv("TMUX_TMPDIR", m_tmp->path().toLocal8Bit());
    qputenv("HOME", m_tmp->path().toLocal8Bit());
    qputenv("SHELL", "/bin/sh");
    qputenv("HISTFILE", ""); // a shell ending late would write it into the removed folder
    for (const char *name : {"X3RO_DECK_SOCKET", "X3RO_DECK_SESSIOND_SOCKET", "X3RO_DECK_INSTANCE_SOCKET", "ENV", "TMUX"}) {
        qunsetenv(name);
    }
    setConfigHome(m_tmp->path() + QStringLiteral("/config"));
    QVERIFY(QDir().mkpath(m_tmp->path() + QStringLiteral("/config/x3ro-deck")));
    for (const char *name : {"a", "b", "d"}) {
        QVERIFY(QDir().mkpath(dir(QLatin1String(name))));
    }
    m_engine = std::make_unique<FakeEngine>(dir(QStringLiteral("docker.sock")), QJsonArray{});
    m_asked.clear();
}

void MainWindowTest::cleanup()
{
    // The window first: its terminals would start their sessions again.
    m_window.reset();
    if (m_app) {
        m_app->sessions()->killAll();
    }
    m_app.reset();
    m_engine.reset();
    m_tmp.reset();
}

void MainWindowTest::writeConfig(const QJsonArray &checkouts) const
{
    const QJsonObject root{
        {QStringLiteral("configVersion"), 6},
        {QStringLiteral("autostartAgents"), false},
        {QStringLiteral("terminalSettings"), QStringLiteral("none")},
        {QStringLiteral("dockerHost"), QStringLiteral("unix://") + dir(QStringLiteral("docker.sock"))},
        {QStringLiteral("sessionBackend"), daemon() ? QStringLiteral("daemon") : QStringLiteral("tmux")},
        {QStringLiteral("agents"),
         QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("main")},
                                {QStringLiteral("kind"), QStringLiteral("custom")},
                                {QStringLiteral("command"), QStringLiteral("sleep 300")}}}},
        {QStringLiteral("defaultAgent"), QStringLiteral("main")},
        {QStringLiteral("checkouts"), checkouts},
    };
    QFile f(m_tmp->path() + QStringLiteral("/config/x3ro-deck/config.json"));
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(QJsonDocument(root).toJson());
}

void MainWindowTest::open(const QJsonArray &checkouts)
{
    writeConfig(checkouts);
    m_app = std::make_unique<AppController>();
    m_window = std::make_unique<MainWindow>(m_app.get());
    m_app->start();
    m_window->show();
}

TerminalHost *MainWindowTest::shell() const
{
    auto *tabs = qobject_cast<QTabWidget *>(m_window->findChild<QStackedWidget *>(QStringLiteral("shellStack"))->currentWidget());
    return tabs ? qobject_cast<TerminalHost *>(tabs->currentWidget()) : nullptr;
}

TerminalHost *MainWindowTest::agent() const
{
    return qobject_cast<TerminalHost *>(m_window->findChild<QStackedWidget *>(QStringLiteral("agentStack"))->currentWidget());
}

bool MainWindowTest::shows(TerminalHost *host, const QString &text)
{
    TerminalScreen *s = host->findChild<TerminalView *>()->screen();
    for (int row = 0; row < s->rows(); ++row) {
        if (s->rowText(row).startsWith(text)) {
            return true;
        }
    }
    return false;
}

void MainWindowTest::answer(const QString &button, int tries)
{
    QTimer::singleShot(50, this, [this, button, tries] {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box) {
            if (tries > 0) {
                answer(button, tries - 1);
            } else {
                m_asked.append(QStringLiteral("(no question)"));
            }
            return;
        }
        m_asked.append(box->text());
        for (QAbstractButton *b : box->buttons()) {
            if (b->text().remove(QLatin1Char('&')) == button) {
                b->click();
                return;
            }
        }
        m_asked.append(QStringLiteral("(no button %1)").arg(button));
        box->reject();
    });
}

void MainWindowTest::otherCheckoutsKeepTheirTerminals()
{
    const QJsonObject a = entry(QStringLiteral("a"), dir(QStringLiteral("a")));
    const QJsonObject b = entry(QStringLiteral("b"), dir(QStringLiteral("b")));
    open({a, b});
    m_app->setTab(QStringLiteral("agents"));
    const QPointer<TerminalHost> agentA = agent();
    m_app->select(1);
    const QPointer<TerminalHost> agentB = agent();
    m_app->setTab(QStringLiteral("docker"));
    const QPointer<TerminalHost> shellB = shell();
    m_app->select(0);
    const QPointer<TerminalHost> shellA = shell();
    QVERIFY(agentA && agentB && shellA && shellB);
    QVERIFY(agentA != agentB && shellA != shellB);
    shellB->sendInput(QStringLiteral("echo kept-\"\"line\n"));
    QTRY_VERIFY_WITH_TIMEOUT(shows(shellB, QStringLiteral("kept-line")), 5000);

    // Reordered: the shown terminal stays its checkout's.
    writeConfig({b, a});
    QVERIFY(m_app->reloadConfig());
    QCOMPARE(m_app->currentIndex(), 1);
    QCOMPARE(shell(), shellA.data());
    m_app->select(0);
    QCOMPARE(shell(), shellB.data());
    m_app->select(1);

    // The current checkout goes: its terminals with it, and the other's show.
    writeConfig({b});
    QVERIFY(m_app->reloadConfig());
    QVERIFY(!agentA && !shellA);
    QVERIFY(agentB && shellB);
    QCOMPARE(shell(), shellB.data());
    QVERIFY(shellB->isAlive() && agentB->isAlive());
    QVERIFY(shows(shellB, QStringLiteral("kept-line")));
    QTest::qWait(1000); // past the reattach delay: nothing starts a's session again
    QVERIFY(!m_app->sessions()->hasSession(QStringLiteral("a")));

    // An added one opens its own.
    writeConfig({entry(QStringLiteral("d"), dir(QStringLiteral("d"))), b});
    QVERIFY(m_app->reloadConfig());
    QCOMPARE(shell(), shellB.data());
    m_app->select(0);
    QVERIFY(shell() && shell() != shellB.data());
}

void MainWindowTest::renamedAgentTerminalReattaches()
{
    open({entry(QStringLiteral("b"), dir(QStringLiteral("b")))});
    m_app->setTab(QStringLiteral("agents"));
    const QPointer<TerminalHost> term = agent();
    QVERIFY(term);
    writeConfig({entry(QStringLiteral("bee"), dir(QStringLiteral("b")))});
    QVERIFY(m_app->reloadConfig());
    QCOMPARE(agent(), term.data());
    QVERIFY(term->isAlive());
    m_app->sessions()->submit(QStringLiteral("bee"), QStringLiteral("echo same-\"\"session"));
    QTRY_VERIFY_WITH_TIMEOUT(shows(term, QStringLiteral("same-session")), 5000);

    // The session ends: the terminal comes back in one under the new name.
    m_app->sessions()->killSession(QStringLiteral("bee"));
    QTRY_VERIFY_WITH_TIMEOUT(!term->isAlive(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(term->isAlive(), 5000);
    QVERIFY(m_app->sessions()->hasSession(QStringLiteral("bee")));
    QVERIFY(!m_app->sessions()->hasSession(QStringLiteral("b")));
    m_app->sessions()->submit(QStringLiteral("bee"), QStringLiteral("echo new-\"\"session"));
    QTRY_VERIFY_WITH_TIMEOUT(shows(term, QStringLiteral("new-session")), 5000);
}

void MainWindowTest::movedCheckoutOpensInTheNewFolder()
{
    open({entry(QStringLiteral("b"), dir(QStringLiteral("b")))});
    m_app->setTab(QStringLiteral("agents"));
    const QPointer<TerminalHost> agentBefore = agent();
    m_app->setTab(QStringLiteral("docker"));
    const QPointer<TerminalHost> shellBefore = shell();
    QVERIFY(agentBefore && shellBefore);
    writeConfig({entry(QStringLiteral("b"), dir(QStringLiteral("d")))});
    QVERIFY(m_app->reloadConfig());
    QVERIFY(!agentBefore && !shellBefore);
    QVERIFY(shell());
    shell()->sendInput(QStringLiteral("touch here\n"));
    QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(dir(QStringLiteral("d/here"))), 5000);
    m_app->setTab(QStringLiteral("agents"));
    QVERIFY(agent() && agent()->isAlive());
}

void MainWindowTest::lastRemovalShowsTheWelcomeScreen()
{
    open({entry(QStringLiteral("b"), dir(QStringLiteral("b")))});
    auto *frame = qobject_cast<QStackedWidget *>(m_window->centralWidget());
    QVERIFY(frame);
    QWidget *layout = frame->currentWidget();
    m_app->setTab(QStringLiteral("agents"));
    writeConfig({});
    QVERIFY(m_app->reloadConfig());
    auto *welcome = qobject_cast<QQuickWidget *>(frame->currentWidget());
    QVERIFY(welcome);
    QVERIFY(welcome->source().toString().endsWith(QStringLiteral("Welcome.qml")));
    QVERIFY(m_window->findChildren<TerminalHost *>().isEmpty());
    m_app->setTab(QStringLiteral("docker"));

    writeConfig({entry(QStringLiteral("d"), dir(QStringLiteral("d")))});
    QVERIFY(m_app->reloadConfig());
    QCOMPARE(frame->currentWidget(), layout);
    QVERIFY(shell() && shell()->isAlive());
}

void MainWindowTest::settingsAskBeforeRemoving()
{
    open({entry(QStringLiteral("a"), dir(QStringLiteral("a"))), entry(QStringLiteral("b"), dir(QStringLiteral("b")))});
    m_app->select(1);
    m_window->openSettings(QStringLiteral("checkouts"));
    auto *settings = m_window->findChild<SettingsDialog *>();
    QVERIFY(settings);
    for (QPushButton *button : settings->findChildren<QPushButton *>()) {
        if (button->isVisible() && button->isEnabled() && button->text() == QLatin1String("Remove")) {
            button->click();
            break;
        }
    }
    QCOMPARE(settings->config().value(QStringLiteral("checkouts")).toArray().size(), 1);

    // Cancel keeps the dialog open and everything running.
    answer(QStringLiteral("Cancel"));
    settings->accept();
    QCOMPARE(m_asked, QStringList{QStringLiteral("Remove b?")});
    QVERIFY(settings->isVisible());
    QCOMPARE(m_app->checkoutCount(), 2);
    QVERIFY(m_app->sessions()->hasSession(QStringLiteral("b")));

    m_asked.clear();
    answer(QStringLiteral("Remove"));
    settings->accept();
    QCOMPARE(m_asked, QStringList{QStringLiteral("Remove b?")});
    QCOMPARE(m_app->checkoutCount(), 1);
    QCOMPARE(m_app->checkout(0).cfg.name, QStringLiteral("a"));
    QVERIFY(!m_app->sessions()->hasSession(QStringLiteral("b")));
    // Applied at once, with no word of a restart.
    QTest::qWait(300);
    QVERIFY(!QApplication::activeModalWidget());
}

void MainWindowTest::settingsSwitchTheBackend()
{
    open({entry(QStringLiteral("b"), dir(QStringLiteral("b")))});
    m_app->setTab(QStringLiteral("agents"));
    const QPointer<TerminalHost> term = agent();
    QVERIFY(term);
    const QString other = daemon() ? QStringLiteral("tmux") : QStringLiteral("daemon");
    m_window->openSettings(QStringLiteral("general"));
    const QPointer<SettingsDialog> settings = m_window->findChild<SettingsDialog *>();
    QVERIFY(settings);
    for (QRadioButton *b : settings->findChildren<QRadioButton *>()) {
        if (b->text().contains(daemon() ? QStringLiteral("tmux") : QStringLiteral("daemon"))) {
            b->setChecked(true);
        }
    }
    QCOMPARE(settings->config().value(QStringLiteral("sessionBackend")).toString(), other);

    // Cancel goes back to the form.
    answer(QStringLiteral("Cancel"));
    settings->accept();
    QCOMPARE(m_asked.size(), 1);
    QVERIFY(m_asked.first().startsWith(QStringLiteral("Agent sessions are still running in")));
    QVERIFY(settings->isVisible());
    QVERIFY(m_app->config().sessionBackend != other);

    m_asked.clear();
    answer(QStringLiteral("Restart agents now"));
    settings->accept();
    QCOMPARE(m_asked.size(), 1);
    QCOMPARE(m_app->config().sessionBackend, other);
    // The same terminal comes back, attached to the new backend's session.
    QTRY_VERIFY_WITH_TIMEOUT(!term->isAlive(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(term->isAlive(), 5000);
    m_app->sessions()->submit(QStringLiteral("b"), QStringLiteral("echo over-\"\"here"));
    QTRY_VERIFY_WITH_TIMEOUT(shows(term, QStringLiteral("over-here")), 5000);
}

void MainWindowTest::welcomeFinishShowsTheLayout()
{
    open({});
    auto *frame = qobject_cast<QStackedWidget *>(m_window->centralWidget());
    QWidget *welcome = frame->currentWidget();
    m_app->setWelcomeFolder(dir(QStringLiteral("a")));
    m_app->finishWelcome();
    QVERIFY(frame->currentWidget() != welcome);
    QVERIFY(shell() && shell()->isAlive());
}

void MainWindowTest::handEditAsksInTheWindow()
{
    const QJsonObject a = entry(QStringLiteral("a"), dir(QStringLiteral("a")));
    open({a, entry(QStringLiteral("b"), dir(QStringLiteral("b")))});
    answer(QStringLiteral("Cancel"));
    writeConfig({a});
    QTRY_COMPARE_WITH_TIMEOUT(m_asked, QStringList{QStringLiteral("Remove b?")}, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!m_app->configError().isEmpty(), 5000);
    QCOMPARE(m_app->checkoutCount(), 2);
}

void MainWindowTest::settingsAskBeforeOverwritingAnEdit()
{
    const QJsonObject a = entry(QStringLiteral("a"), dir(QStringLiteral("a")));
    open({a});
    m_window->openSettings(QStringLiteral("general"));
    const QPointer<SettingsDialog> settings = m_window->findChild<SettingsDialog *>();
    QVERIFY(settings);
    writeConfig({a, entry(QStringLiteral("b"), dir(QStringLiteral("b")))});
    QTRY_COMPARE_WITH_TIMEOUT(m_app->checkoutCount(), 2, 5000);

    answer(QStringLiteral("Cancel"));
    settings->accept();
    QCOMPARE(m_asked, QStringList{QStringLiteral("config.json changed while Settings was open.")});
    QVERIFY(settings->isVisible());
    QCOMPARE(m_app->checkoutCount(), 2);
}

QTEST_MAIN(MainWindowTest)
#include "tst_mainwindow.moc"
