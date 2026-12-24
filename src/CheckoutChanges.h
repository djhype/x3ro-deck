// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "Config.h"

#include <QList>
#include <QString>

// What turns the running checkout list into another one. A checkout is
// recognized by its folder first (a new name is a rename), then by its name (a
// new folder is a move); with both changed it is another checkout.
struct CheckoutChanges
{
    // Per checkout of the new list: its index in the running one, or -1 when new.
    QList<int> from;
    // Indexes in the running list.
    QList<int> removed;
    QList<int> moved;
    QList<int> disabled; // turned off, and neither removed nor moved

    static CheckoutChanges between(const QList<CheckoutConfig> &running, const QList<CheckoutConfig> &next);
};

// The question to ask before a change that ends running work.
struct ChangeQuestion
{
    QString title;
    QString text;
    QString details;
    QString button;
    bool needed() const { return !text.isEmpty(); }

    // Asks about every removal, and about enabled checkouts that are turned
    // off or moved.
    static ChangeQuestion about(const QList<CheckoutConfig> &running, const QList<CheckoutConfig> &next);
};
