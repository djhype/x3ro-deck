// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

// SwitchingBackend over a private tmux server (the old backend) and a private
// x3ro-deck-sessiond (the new one): old sessions keep working until they
// exit, new ones start in the daemon.
#include "DaemonBackend.h"
#include "SwitchingBackend.h"
#include "TestEnv.h"
#include "TmuxManager.h"

#include <QFile>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class BackendSwitchTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_tmp.isValid());
        QFile::setPermissions(m_tmp.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        qputenv("XDG_RUNTIME_DIR", m_tmp.path().toLocal8Bit());
        qputenv("TMUX_TMPDIR", m_tmp.path().toLocal8Bit());
        setConfigHome(m_tmp.path() + QStringLiteral("/config"));
        qputenv("SHELL", "/bin/sh");
    }

    void oldSessionsFinishWhereTheyAre()
    {
        const QString dir = m_tmp.path();
        auto *tmux = new TmuxManager;
        auto *daemon = new DaemonBackend;
        const QStringList shell{QStringLiteral("/bin/sh")};
        QVERIFY(tmux->createSession(QStringLiteral("old"), dir, QString(), {}, shell));
        SwitchingBackend both(daemon, tmux);

        // The old session is still reachable, and commands reach it in tmux.
        QVERIFY(both.hasSession(QStringLiteral("old")));
        QCOMPARE(both.attachCommand(QStringLiteral("old")), tmux->attachCommand(QStringLiteral("old")));
        const QString marker = dir + QStringLiteral("/old.txt");
        both.submit(QStringLiteral("old"), QStringLiteral("echo still-here > ") + marker);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(marker), 5000);

        // New sessions start in the daemon.
        QVERIFY(both.createSession(QStringLiteral("new"), dir, QString(), {}, shell));
        QVERIFY(daemon->hasSession(QStringLiteral("new")));
        QVERIFY(!tmux->hasSession(QStringLiteral("new")));
        QVERIFY(both.attachChannel(QStringLiteral("old"), 24, 80, this) == nullptr);

        // One poll reports both backends' sessions.
        QSignalSpy panes(&both, &SessionBackend::foregroundProcesses);
        QSignalSpy drained(&both, &SwitchingBackend::drained);
        both.startPolling(200);
        using Panes = QHash<QString, QStringList>;
        auto lastSize = [&panes] {
            return panes.isEmpty() ? -1 : int(panes.last().at(0).value<Panes>().size());
        };
        QTRY_COMPARE_WITH_TIMEOUT(lastSize(), 2, 5000);

        // The old session exits: the switch is over, and the checkout's next
        // session starts in the daemon under the same name.
        both.sendKeys(QStringLiteral("old"), {QStringLiteral("exit"), QStringLiteral("Enter")});
        QTRY_COMPARE_WITH_TIMEOUT(drained.size(), 1, 5000);
        QVERIFY(!both.hasSession(QStringLiteral("old")));
        QVERIFY(both.createSession(QStringLiteral("old"), dir, QString(), {}, shell));
        QVERIFY(daemon->hasSession(QStringLiteral("old")));
        both.killAll();
    }

    // One backend's sessions alone would make the other's agents look gone.
    void reportsOnlyWhatBothSaid()
    {
        auto *tmux = new TmuxManager;
        auto *daemon = new DaemonBackend;
        SwitchingBackend both(daemon, tmux);
        QSignalSpy panes(&both, &SessionBackend::foregroundProcesses);
        daemon->startPolling(60000); // answers before it returns
        QCOMPARE(panes.size(), 0);
        tmux->startPolling(60000);
        QTRY_COMPARE_WITH_TIMEOUT(panes.size(), 1, 5000);
    }

    // tmux installed while the app runs is polled again.
    void tmuxInstalledLater()
    {
        const QByteArray path = qgetenv("PATH");
        const auto restore = qScopeGuard([&path] { qputenv("PATH", path); });
        TmuxManager tmux;
        QSignalSpy panes(&tmux, &SessionBackend::foregroundProcesses);
        qputenv("PATH", m_tmp.path().toLocal8Bit());
        tmux.startPolling(100);
        QTRY_VERIFY_WITH_TIMEOUT(!panes.isEmpty(), 3000); // no tmux, so no sessions
        qputenv("PATH", path);
        QVERIFY(tmux.createSession(QStringLiteral("late"), m_tmp.path(), QString(), {}, {QStringLiteral("/bin/sh")}));
        using Panes = QHash<QString, QStringList>;
        QTRY_VERIFY_WITH_TIMEOUT(panes.last().at(0).value<Panes>().contains(QStringLiteral("late")), 5000);
        tmux.killAll();
    }

    // A poll that was under way when a session was renamed, or one backend's
    // last answer, must not report the old name.
    void renameLeavesNoOldName()
    {
        const QString dir = m_tmp.path();
        const QStringList shell{QStringLiteral("/bin/sh")};
        auto *tmux = new TmuxManager;
        auto *daemon = new DaemonBackend;
        QVERIFY(tmux->createSession(QStringLiteral("before"), dir, QString(), {}, shell));
        SwitchingBackend both(daemon, tmux);
        using Panes = QHash<QString, QStringList>;
        QSignalSpy panes(&both, &SessionBackend::foregroundProcesses);
        auto reported = [&panes](const QString &name) {
            return std::any_of(panes.cbegin(), panes.cend(),
                               [&](const QList<QVariant> &p) { return p.at(0).value<Panes>().contains(name); });
        };
        both.startPolling(60000); // tmux answers later, after the rename below
        QVERIFY(both.renameSession(QStringLiteral("before"), QStringLiteral("after")));
        QTRY_VERIFY_WITH_TIMEOUT(reported(QStringLiteral("after")), 5000);
        QVERIFY(!reported(QStringLiteral("before")));

        panes.clear();
        QVERIFY(both.renameSession(QStringLiteral("after"), QStringLiteral("again")));
        daemon->startPolling(60000); // merges with tmux's earlier answer
        QVERIFY(reported(QStringLiteral("again")));
        QVERIFY(!reported(QStringLiteral("after")));
        both.killAll();
    }

private:
    QTemporaryDir m_tmp;
};

QTEST_GUILESS_MAIN(BackendSwitchTest)
#include "tst_backendswitch.moc"
