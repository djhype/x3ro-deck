// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

#include "CheckoutChanges.h"

#include <QtTest>

namespace
{
CheckoutConfig co(const char *name, const char *path, bool enabled = true)
{
    CheckoutConfig c;
    c.name = QLatin1String(name);
    c.path = QLatin1String(path);
    c.enabled = enabled;
    return c;
}
} // namespace

class CheckoutChangesTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void recognizesCheckouts()
    {
        const QList<CheckoutConfig> now{co("a", "/a"), co("b", "/b"), co("c", "/c")};
        // Reordered, renamed, and a new one.
        CheckoutChanges d = CheckoutChanges::between(now, {co("c", "/c"), co("bee", "/b"), co("a", "/a"), co("d", "/d")});
        QCOMPARE(d.from, (QList<int>{2, 1, 0, -1}));
        QVERIFY(d.removed.isEmpty() && d.moved.isEmpty() && d.disabled.isEmpty());
        // Swapped names are two renames.
        d = CheckoutChanges::between(now, {co("b", "/a"), co("a", "/b"), co("c", "/c")});
        QCOMPARE(d.from, (QList<int>{0, 1, 2}));
        QVERIFY(d.moved.isEmpty());
        // Same name elsewhere is a move; a new name and folder is another checkout.
        d = CheckoutChanges::between(now, {co("a", "/x"), co("n", "/y"), co("c", "/c", false)});
        QCOMPARE(d.from, (QList<int>{0, -1, 2}));
        QCOMPARE(d.moved, QList<int>{0});
        QCOMPARE(d.removed, QList<int>{1});
        QCOMPARE(d.disabled, QList<int>{2});
        // a goes and b takes its name: b is renamed, not a moved.
        d = CheckoutChanges::between(now, {co("a", "/b"), co("c", "/c")});
        QCOMPARE(d.from, (QList<int>{1, 2}));
        QCOMPARE(d.removed, QList<int>{0});
        // Two checkouts of one folder keep their own names.
        d = CheckoutChanges::between({co("a", "/a"), co("b", "/a")}, {co("b", "/a"), co("a", "/a")});
        QCOMPARE(d.from, (QList<int>{1, 0}));
    }

    void asksOnlyWhenWorkEnds()
    {
        const QList<CheckoutConfig> now{co("a", "/a"), co("b", "/b"), co("off", "/off", false)};
        QVERIFY(!ChangeQuestion::about(now, now).needed());
        QVERIFY(!ChangeQuestion::about(now, {co("off", "/off"), co("bee", "/b"), co("a", "/a"), co("n", "/n")}).needed());
        // A disabled checkout has nothing to lose in a move.
        QVERIFY(!ChangeQuestion::about(now, {co("a", "/a"), co("b", "/b"), co("off", "/x", false)}).needed());

        ChangeQuestion q = ChangeQuestion::about(now, {co("a", "/a"), co("off", "/off", false)});
        QCOMPARE(q.text, QStringLiteral("Remove b?"));
        QCOMPARE(q.button, QStringLiteral("Remove"));
        QVERIFY(q.details.contains(QStringLiteral("its running containers will be stopped")));
        q = ChangeQuestion::about(now, {co("a", "/a"), co("b", "/b")});
        QCOMPARE(q.text, QStringLiteral("Remove off?"));
        q = ChangeQuestion::about(now, {co("a", "/a", false), co("b", "/b", false), co("off", "/off", false)});
        QCOMPARE(q.text, QStringLiteral("Disable 2 checkouts?"));
        QVERIFY(q.details.startsWith(QStringLiteral("a\nb\n\n")));
        q = ChangeQuestion::about(now, {co("a", "/x"), co("b", "/b"), co("off", "/off", false)});
        QCOMPARE(q.text, QStringLiteral("Move a?"));
        QVERIFY(q.details.contains(QStringLiteral("Containers started from the old folder keep running")));
        q = ChangeQuestion::about(now, {co("a", "/x", false), co("b", "/b"), co("off", "/off", false)});
        QCOMPARE(q.text, QStringLiteral("Disable a?"));
        q = ChangeQuestion::about(now, {co("a", "/x"), co("off", "/off", false)});
        QCOMPARE(q.text, QStringLiteral("Apply these checkout changes?"));
        QVERIFY(q.details.contains(QStringLiteral("Remove b. ")) && q.details.contains(QStringLiteral("Move a. ")));
    }
};

QTEST_GUILESS_MAIN(CheckoutChangesTest)
#include "tst_checkoutchanges.moc"
