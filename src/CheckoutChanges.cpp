// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

#include "CheckoutChanges.h"

#include "Paths.h"

#include <QStringList>

CheckoutChanges CheckoutChanges::between(const QList<CheckoutConfig> &running, const QList<CheckoutConfig> &next)
{
    CheckoutChanges out;
    out.from = QList<int>(next.size(), -1);
    QList<bool> taken(running.size(), false);
    auto match = [&](auto same) {
        for (int n = 0; n < next.size(); ++n) {
            for (int r = 0; out.from.at(n) < 0 && r < running.size(); ++r) {
                if (!taken.at(r) && same(running.at(r), next.at(n))) {
                    out.from[n] = r;
                    taken[r] = true;
                }
            }
        }
    };
    const auto samePath = [](const CheckoutConfig &a, const CheckoutConfig &b) {
        return Paths::same(a.path, b.path);
    };
    const auto sameName = [](const CheckoutConfig &a, const CheckoutConfig &b) {
        return a.name == b.name;
    };
    match([&](const CheckoutConfig &a, const CheckoutConfig &b) { return sameName(a, b) && samePath(a, b); });
    match(samePath);
    match(sameName);

    for (int r = 0; r < running.size(); ++r) {
        if (!taken.at(r)) {
            out.removed.append(r);
        }
    }
    for (int n = 0; n < next.size(); ++n) {
        const int r = out.from.at(n);
        if (r < 0) {
            continue;
        }
        if (!samePath(running.at(r), next.at(n))) {
            out.moved.append(r);
        } else if (running.at(r).enabled && !next.at(n).enabled) {
            out.disabled.append(r);
        }
    }
    return out;
}

ChangeQuestion ChangeQuestion::about(const QList<CheckoutConfig> &running, const QList<CheckoutConfig> &next)
{
    const CheckoutChanges changes = CheckoutChanges::between(running, next);
    QStringList removed;
    QStringList disabled;
    QStringList moved;
    for (int r : changes.removed) {
        removed.append(running.at(r).name);
    }
    for (int r : changes.disabled) {
        disabled.append(running.at(r).name);
    }
    for (int n = 0; n < next.size(); ++n) {
        const int r = changes.from.at(n);
        if (r < 0 || !changes.moved.contains(r) || !running.at(r).enabled) {
            continue;
        }
        // Moved and turned off at once: nothing starts in the new folder.
        (next.at(n).enabled ? moved : disabled).append(running.at(r).name);
    }

    const auto ends = [](qsizetype count) {
        return QStringLiteral("All active terminals and agent sessions for %1 will be terminated, along with whatever runs in them, "
                              "and %2 running containers will be stopped.")
            .arg(count == 1 ? QStringLiteral("this checkout") : QStringLiteral("these checkouts"),
                 count == 1 ? QStringLiteral("its") : QStringLiteral("their"));
    };
    const QString filesStay = QStringLiteral("Nothing in the folder is deleted.");
    const auto restarts = [](qsizetype count) {
        return QStringLiteral("All active terminals and agent sessions for %1 will be terminated, along with whatever runs in them, "
                              "and new ones open in the new folder. Containers started from the old folder keep running.")
            .arg(count == 1 ? QStringLiteral("this checkout") : QStringLiteral("these checkouts"));
    };

    ChangeQuestion q;
    const int kinds = !removed.isEmpty() + !disabled.isEmpty() + !moved.isEmpty();
    if (kinds == 0) {
        return q;
    }
    if (kinds > 1) {
        q.title = QStringLiteral("Change checkouts");
        q.text = QStringLiteral("Apply these checkout changes?");
        q.button = QStringLiteral("Apply");
        QStringList parts;
        if (!removed.isEmpty()) {
            parts.append(QStringLiteral("Remove %1. ").arg(removed.join(QStringLiteral(", "))) + ends(removed.size()));
        }
        if (!disabled.isEmpty()) {
            parts.append(QStringLiteral("Disable %1. ").arg(disabled.join(QStringLiteral(", "))) + ends(disabled.size()));
        }
        if (!moved.isEmpty()) {
            parts.append(QStringLiteral("Move %1. ").arg(moved.join(QStringLiteral(", "))) + restarts(moved.size()));
        }
        q.details = parts.join(QStringLiteral("\n\n"));
        return q;
    }
    const QStringList &names = !removed.isEmpty() ? removed : !disabled.isEmpty() ? disabled : moved;
    q.button = !removed.isEmpty() ? QStringLiteral("Remove") : !disabled.isEmpty() ? QStringLiteral("Disable") : QStringLiteral("Move");
    q.title = QStringLiteral("%1 checkout").arg(q.button);
    q.text = names.size() == 1 ? QStringLiteral("%1 %2?").arg(q.button, names.first())
                               : QStringLiteral("%1 %2 checkouts?").arg(q.button).arg(names.size());
    q.details = names.size() == 1 ? QString() : names.join(QLatin1Char('\n')) + QStringLiteral("\n\n");
    q.details += !moved.isEmpty() ? restarts(names.size()) : ends(names.size());
    if (!removed.isEmpty()) {
        q.details += QLatin1Char(' ') + filesStay;
    }
    return q;
}
