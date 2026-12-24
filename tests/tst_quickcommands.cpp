// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

// CommandDetector and QuickCommands against fixture projects in
// tests/fixtures/quick.
#include "CommandDetector.h"
#include "Config.h"
#include "QuickCommands.h"
#include "TestEnv.h"
#include "ToolchainDetectors.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

namespace
{
const QString kFixture = QStringLiteral(X3RO_DECK_FIXTURES "/quick/make-pnpm");
const QString kKey = QStringLiteral("key");

void write(const QString &path, const QByteArray &data)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(data);
}

QStringList labels(const QList<DetectedCommand> &list, const QString &source)
{
    QStringList out;
    for (const DetectedCommand &d : list) {
        if (d.source == source) {
            out << d.label;
        }
    }
    return out;
}
} // namespace

class TestQuickCommands : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("x3ro-deck-test"));
        QCoreApplication::setApplicationName(QStringLiteral("tst_quickcommands"));
        QVERIFY(m_config.isValid());
        setConfigHome(m_config.path());
    }

    void makefileTargets()
    {
        const QList<DetectedCommand> found = MakefileDetector().detect(kFixture);
        QCOMPARE(labels(found, QStringLiteral("Makefile")),
                 (QStringList{QStringLiteral("build"), QStringLiteral("test"), QStringLiteral("lint"), QStringLiteral("fmt"),
                              QStringLiteral("clean"), QStringLiteral("long")}));
        QCOMPARE(found.first().command, QStringLiteral("make build"));
        QCOMPARE(found.first().group, QStringLiteral("make"));
    }

    void makefileNamesInMakesOrder()
    {
        QTemporaryDir dir;
        write(dir.filePath(QStringLiteral("Makefile")), "a:\n");
        write(dir.filePath(QStringLiteral("GNUmakefile")), "b:\n");
        const QList<DetectedCommand> found = MakefileDetector().detect(dir.path());
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().label, QStringLiteral("b"));
        QCOMPARE(found.first().source, QStringLiteral("GNUmakefile"));
    }

    void packageScriptsInFileOrder()
    {
        const QList<DetectedCommand> found = PackageJsonDetector().detect(kFixture);
        QCOMPARE(labels(found, QStringLiteral("package.json")),
                 (QStringList{QStringLiteral("dev"), QStringLiteral("test"), QStringLiteral("build"), QStringLiteral("a:b")}));
        // The lockfile beats the packageManager field.
        QCOMPARE(found.at(1).command, QStringLiteral("pnpm run test"));
        QCOMPARE(found.at(1).group, QStringLiteral("pnpm"));
    }

    void packageManagerFromLockfiles_data()
    {
        QTest::addColumn<QString>("lockfile");
        QTest::addColumn<QByteArray>("json");
        QTest::addColumn<QString>("pm");
        QTest::newRow("yarn") << QStringLiteral("yarn.lock") << QByteArray("{}") << QStringLiteral("yarn");
        QTest::newRow("bun binary") << QStringLiteral("bun.lockb") << QByteArray("{}") << QStringLiteral("bun");
        QTest::newRow("bun text") << QStringLiteral("bun.lock") << QByteArray("{}") << QStringLiteral("bun");
        QTest::newRow("npm") << QStringLiteral("package-lock.json") << QByteArray("{}") << QStringLiteral("npm");
        QTest::newRow("declared") << QString() << QByteArray(R"({"packageManager": "pnpm@9.1.0"})") << QStringLiteral("pnpm");
        QTest::newRow("unknown") << QString() << QByteArray(R"({"packageManager": "deno@2"})") << QStringLiteral("npm");
        QTest::newRow("none") << QString() << QByteArray("{}") << QStringLiteral("npm");
    }

    void packageManagerFromLockfiles()
    {
        QFETCH(QString, lockfile);
        QFETCH(QByteArray, json);
        QFETCH(QString, pm);
        QTemporaryDir dir;
        if (!lockfile.isEmpty()) {
            write(dir.filePath(lockfile), "");
        }
        QCOMPARE(PackageJsonDetector::packageManager(dir.path(), json), pm);
    }

    void taskRunners()
    {
        const QString dir = QStringLiteral(X3RO_DECK_FIXTURES "/quick/runners");
        auto describe = [](const QList<DetectedCommand> &list) {
            QStringList out;
            for (const DetectedCommand &d : list) {
                out << d.label + QLatin1Char('|') + d.command + QLatin1Char('|') + d.description;
            }
            return out;
        };
        QCOMPARE(describe(JustfileDetector().detect(dir)),
                 (QStringList{QStringLiteral("build|just build|Build everything"), QStringLiteral("test|just test|Run the tests"),
                              QStringLiteral("serve|just serve|"), QStringLiteral("quiet|just quiet|")}));
        QCOMPARE(describe(TaskfileDetector().detect(dir)),
                 (QStringList{QStringLiteral("build|task build|Build the app"), QStringLiteral("lint:go|task lint:go|Lint Go code"),
                              QStringLiteral("test|task test|")}));
        QCOMPARE(
            describe(MiseDetector().detect(dir)),
            (QStringList{QStringLiteral("fmt|mise run fmt|"), QStringLiteral("check|mise run check|Type-check"),
                         QStringLiteral("build|mise run build|Build with esbuild"), QStringLiteral("db:migrate|mise run db:migrate|")}));

        // All three show up, each under its own file.
        QSet<QString> sources;
        for (const DetectedCommand &d : CommandDetector::detectAll(dir)) {
            sources.insert(d.source);
        }
        QCOMPARE(sources, (QSet<QString>{QStringLiteral("justfile"), QStringLiteral("Taskfile.yml"), QStringLiteral("mise.toml")}));
    }

    void toolchains()
    {
        auto describe = [](const QList<DetectedCommand> &list) {
            QStringList out;
            for (const DetectedCommand &d : list) {
                out << d.label + QLatin1Char('|') + d.command + QLatin1Char('|') + d.source + QLatin1Char('|') + d.description;
            }
            return out;
        };
        const QString fixtures = QStringLiteral(X3RO_DECK_FIXTURES "/quick/");
        QCOMPARE(describe(CargoDetector().detect(fixtures + QStringLiteral("cargo"))),
                 (QStringList{QStringLiteral("build|cargo build|Cargo.toml|"), QStringLiteral("test|cargo test|Cargo.toml|"),
                              QStringLiteral("run|cargo run|Cargo.toml|"), QStringLiteral("clippy|cargo clippy|Cargo.toml|"),
                              QStringLiteral("b|cargo b|.cargo/config.toml|cargo build"),
                              QStringLiteral("rr|cargo rr|.cargo/config.toml|cargo run --release"),
                              QStringLiteral("xtask|cargo xtask|.cargo/config.toml|cargo run --package xtask --")}));
        QCOMPARE(describe(GoDetector().detect(fixtures + QStringLiteral("go"))),
                 (QStringList{QStringLiteral("build|go build ./...|go.mod|"), QStringLiteral("test|go test ./...|go.mod|"),
                              QStringLiteral("vet|go vet ./...|go.mod|")}));
        QCOMPARE(describe(DenoDetector().detect(fixtures + QStringLiteral("deno"))),
                 (QStringList{QStringLiteral("dev|deno task dev|deno.jsonc|"),
                              QStringLiteral("check|deno task check|deno.jsonc|Type-check // not a comment"),
                              QStringLiteral("test|deno task test|deno.jsonc|")}));
        QCOMPARE(describe(PyprojectDetector().detect(fixtures + QStringLiteral("py-uv"))),
                 (QStringList{QStringLiteral("serve|uv run serve|pyproject.toml|"),
                              QStringLiteral("fixture-admin|uv run fixture-admin|pyproject.toml|"),
                              QStringLiteral("lint|uv run poe lint|pyproject.toml|"),
                              QStringLiteral("fmt|uv run poe fmt|pyproject.toml|Format the code"),
                              QStringLiteral("test|uv run poe test|pyproject.toml|Run the tests")}));
        QCOMPARE(describe(PyprojectDetector().detect(fixtures + QStringLiteral("py-poetry"))),
                 QStringList{QStringLiteral("migrate|poetry run migrate|pyproject.toml|")});
        QCOMPARE(describe(ToxDetector().detect(fixtures + QStringLiteral("py-tox"))),
                 (QStringList{QStringLiteral("py311|tox -e py311|tox.ini|"), QStringLiteral("py312|tox -e py312|tox.ini|"),
                              QStringLiteral("lint|tox -e lint|tox.ini|"), QStringLiteral("docs|tox -e docs|tox.ini|"),
                              QStringLiteral("typing|tox -e typing|tox.ini|")}));
        QCOMPARE(
            describe(ToxDetector().detect(fixtures + QStringLiteral("py-toxtoml"))),
            (QStringList{QStringLiteral("3.12|tox -e 3.12|pyproject.toml · tox|"), QStringLiteral("type|tox -e type|pyproject.toml · tox|"),
                         QStringLiteral("docs|tox -e docs|pyproject.toml · tox|")}));
        QVERIFY(ToxDetector().detect(fixtures + QStringLiteral("py-uv")).isEmpty());
        QCOMPARE(describe(NoxDetector().detect(fixtures + QStringLiteral("py-nox"))),
                 (QStringList{QStringLiteral("tests|nox -s tests|noxfile.py|"), QStringLiteral("type-check|nox -s type-check|noxfile.py|"),
                              QStringLiteral("django|nox -s django|noxfile.py|")}));
        QCOMPARE(describe(ComposerDetector().detect(fixtures + QStringLiteral("php"))),
                 (QStringList{QStringLiteral("test|composer run test|composer.json|"),
                              QStringLiteral("lint|composer run lint|composer.json|Check the coding standard"),
                              QStringLiteral("analyse|composer run analyse|composer.json|")}));
        QCOMPARE(
            describe(ArtisanDetector().detect(fixtures + QStringLiteral("php"))),
            (QStringList{QStringLiteral("serve|php artisan serve|artisan|"), QStringLiteral("migrate|php artisan migrate|artisan|"),
                         QStringLiteral("test|php artisan test|artisan|"), QStringLiteral("queue:work|php artisan queue:work|artisan|")}));
        QCOMPARE(describe(RakeDetector().detect(fixtures + QStringLiteral("ruby"))),
                 (QStringList{QStringLiteral("test|rake test|Rakefile|Run the tests"), QStringLiteral("default|rake default|Rakefile|"),
                              QStringLiteral("db:migrate|rake db:migrate|Rakefile|Migrate the database"),
                              QStringLiteral("db:seed:users|rake db:seed:users|Rakefile|"), QStringLiteral("build|rake build|Rakefile|")}));
        QCOMPARE(
            describe(GradleDetector().detect(fixtures + QStringLiteral("gradle"))),
            (QStringList{QStringLiteral("build|./gradlew build|build.gradle.kts|"), QStringLiteral("test|./gradlew test|build.gradle.kts|"),
                         QStringLiteral("run|./gradlew run|build.gradle.kts|"),
                         QStringLiteral("bootRun|./gradlew bootRun|build.gradle.kts|")}));
        QCOMPARE(describe(GradleDetector().detect(fixtures + QStringLiteral("gradle-plain"))),
                 (QStringList{QStringLiteral("build|gradle build|build.gradle|"), QStringLiteral("test|gradle test|build.gradle|")}));
        QCOMPARE(describe(MavenDetector().detect(fixtures + QStringLiteral("maven"))),
                 (QStringList{QStringLiteral("package|./mvnw package|pom.xml|"), QStringLiteral("test|./mvnw test|pom.xml|"),
                              QStringLiteral("verify|./mvnw verify|pom.xml|")}));
        QCOMPARE(MavenDetector().detect(fixtures + QStringLiteral("maven-plain")).first().command, QStringLiteral("mvn package"));
        // Nothing where the project files are missing.
        QVERIFY(CargoDetector().detect(fixtures + QStringLiteral("go")).isEmpty());
        QVERIFY(GoDetector().detect(fixtures + QStringLiteral("cargo")).isEmpty());
        QVERIFY(DenoDetector().detect(fixtures + QStringLiteral("go")).isEmpty());
    }

    void renamedRecipeUpdatesLive()
    {
        QTemporaryDir dir;
        write(dir.filePath(QStringLiteral("justfile")), "build:\n    echo\n");
        QuickCommands quick;
        quick.watch(kKey, QStringLiteral("just"), dir.path());
        QCOMPARE(labels(quick.detected(kKey), QStringLiteral("justfile")), QStringList{QStringLiteral("build")});
        write(dir.filePath(QStringLiteral("justfile")), "compile:\n    echo\n");
        QTRY_COMPARE_WITH_TIMEOUT(labels(quick.detected(kKey), QStringLiteral("justfile")), QStringList{QStringLiteral("compile")}, 1000);
    }

    void checkoutCommandsOverrideGlobalOnes()
    {
        const QList<QuickCommand> global{{QStringLiteral("Test"), QStringLiteral("make test"), QStringLiteral("check")},
                                         {QStringLiteral("Seed"), QStringLiteral("make seed"), QStringLiteral("data")}};
        const QList<QuickCommand> own{{QStringLiteral("Lint"), QStringLiteral("make lint"), QStringLiteral("check")},
                                      {QStringLiteral("Test"), QStringLiteral("pnpm test"), QStringLiteral("env")}};
        const QList<QuickCommand> merged = mergeQuickCommands(global, own);
        auto describe = [](const QList<QuickCommand> &list) {
            QStringList out;
            for (const QuickCommand &q : list) {
                out.append(QStringLiteral("%1|%2|%3").arg(q.label, q.command, q.group));
            }
            return out;
        };
        // The override keeps the global command's place; the rest follow.
        QCOMPARE(describe(merged),
                 (QStringList{QStringLiteral("Test|pnpm test|env"), QStringLiteral("Seed|make seed|data"),
                              QStringLiteral("Lint|make lint|check")}));
        QCOMPARE(describe(mergeQuickCommands(global, {})), describe(global));
        QCOMPARE(describe(mergeQuickCommands({}, own)), describe(own));

        // Pins follow the label, so a pinned global command stays pinned when a checkout overrides it.
        QTemporaryDir empty;
        QuickCommands quick;
        quick.watch(kKey, QStringLiteral("override"), empty.path());
        quick.setPinned(kKey, QStringLiteral("Manual:Seed"), true);
        const QList<QuickEntry> e
            = quick.entries(kKey, mergeQuickCommands(global, {{QStringLiteral("Seed"), QStringLiteral("just seed"), {}}}));
        QCOMPARE(e.first().command, QStringLiteral("just seed"));
        QVERIFY(e.first().pinned);
        quick.setPinned(kKey, QStringLiteral("Manual:Seed"), false);
    }

    void entriesMergePinAndHide()
    {
        QuickCommands quick;
        quick.watch(kKey, QStringLiteral("fixture"), kFixture);
        const QList<QuickCommand> manual{{QStringLiteral("Seed"), QStringLiteral("make seed"), QStringLiteral("data")}};
        QList<QuickEntry> e = quick.entries(kKey, manual);
        QCOMPARE(e.first().key, QStringLiteral("Manual:Seed"));
        QCOMPARE(e.at(1).source, QStringLiteral("Makefile"));
        QCOMPARE(e.last().source, QStringLiteral("package.json"));

        quick.setPinned(kKey, QStringLiteral("package.json:build"), true);
        quick.setHidden(kKey, QStringLiteral("Makefile:clean"), true);
        e = quick.entries(kKey, manual);
        QCOMPARE(e.first().key, QStringLiteral("package.json:build"));
        QVERIFY(e.first().pinned);
        QCOMPARE(e.at(1).key, QStringLiteral("Manual:Seed"));

        // Another instance (a restart) reads the same flags.
        QuickCommands again;
        again.watch(kKey, QStringLiteral("fixture"), kFixture);
        e = again.entries(kKey, manual);
        QCOMPARE(e.first().key, QStringLiteral("package.json:build"));
        const auto clean = std::find_if(e.begin(), e.end(), [](const QuickEntry &q) { return q.key == QLatin1String("Makefile:clean"); });
        QVERIFY(clean != e.end() && clean->hidden);

        again.setPinned(kKey, QStringLiteral("package.json:build"), false);
        again.setHidden(kKey, QStringLiteral("Makefile:clean"), false);
        QCOMPARE(again.entries(kKey, manual).first().key, QStringLiteral("Manual:Seed"));
    }

    void renameTakesFlagsAlong()
    {
        QTemporaryDir one, two;
        write(one.filePath(QStringLiteral("justfile")), "build:\n    echo\n");
        QuickCommands quick;
        quick.watch(QStringLiteral("1"), QStringLiteral("one"), one.path());
        quick.watch(QStringLiteral("2"), QStringLiteral("two"), two.path());
        quick.setPinned(QStringLiteral("1"), QStringLiteral("justfile:build"), true);
        quick.setHidden(QStringLiteral("2"), QStringLiteral("Manual:x"), true);
        // The names swap; each checkout keeps its own flags.
        quick.rename({{QStringLiteral("1"), QStringLiteral("two")}, {QStringLiteral("2"), QStringLiteral("one")}});
        QVERIFY(quick.entries(QStringLiteral("1"), {}).first().pinned);
        QCOMPARE(QSettings().value(QStringLiteral("quick/two/pinned")).toStringList(), QStringList{QStringLiteral("justfile:build")});
        QCOMPARE(QSettings().value(QStringLiteral("quick/one/hidden")).toStringList(), QStringList{QStringLiteral("Manual:x")});
        QVERIFY(!QSettings().contains(QStringLiteral("quick/one/pinned")));
        QVERIFY(!QSettings().contains(QStringLiteral("quick/two/hidden")));
        QSettings().remove(QStringLiteral("quick/two"));
        QSettings().remove(QStringLiteral("quick/one"));

        // Unwatched: nothing left to list, and its files report no more.
        QSignalSpy changed(&quick, &QuickCommands::changed);
        quick.unwatch(QStringLiteral("1"));
        QVERIFY(quick.detected(QStringLiteral("1")).isEmpty());
        write(one.filePath(QStringLiteral("justfile")), "other:\n    echo\n");
        QTest::qWait(400);
        QCOMPARE(changed.size(), 0);
    }

    void rescansWhenFilesChange()
    {
        QTemporaryDir dir;
        write(dir.filePath(QStringLiteral("package.json")), R"({"scripts": {"dev": "vite"}})");
        QuickCommands quick;
        quick.watch(kKey, QStringLiteral("live"), dir.path());
        QCOMPARE(quick.detected(kKey).size(), 1);
        QSignalSpy changed(&quick, &QuickCommands::changed);

        QElapsedTimer timer;
        timer.start();
        write(dir.filePath(QStringLiteral("package.json")), R"({"scripts": {"dev": "vite", "test": "vitest"}})");
        QTRY_COMPARE_WITH_TIMEOUT(quick.detected(kKey).size(), 2, 1000);
        QVERIFY(timer.elapsed() < 1000);
        QCOMPARE(changed.size(), 1);

        // A file that appears, and one replaced by rename (how editors save).
        write(dir.filePath(QStringLiteral("Makefile")), "up:\n\techo\n");
        QTRY_COMPARE_WITH_TIMEOUT(quick.detected(kKey).size(), 3, 1000);
        write(dir.filePath(QStringLiteral("package.json.tmp")), R"({"scripts": {"x": "y"}})");
        QFile::remove(dir.filePath(QStringLiteral("package.json")));
        QVERIFY(QFile::rename(dir.filePath(QStringLiteral("package.json.tmp")), dir.filePath(QStringLiteral("package.json"))));
        QTRY_COMPARE_WITH_TIMEOUT(labels(quick.detected(kKey), QStringLiteral("package.json")), QStringList{QStringLiteral("x")}, 1000);
        write(dir.filePath(QStringLiteral("package.json")), R"({"scripts": {"x": "y", "z": "w"}})");
        QTRY_COMPARE_WITH_TIMEOUT(labels(quick.detected(kKey), QStringLiteral("package.json")).size(), 2, 1000);
    }

private:
    QTemporaryDir m_config;
};

QTEST_GUILESS_MAIN(TestQuickCommands)
#include "tst_quickcommands.moc"
