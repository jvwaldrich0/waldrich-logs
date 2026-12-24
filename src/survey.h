// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "journal.h"

#include <QStringList>
#include <atomic>

// What there is in the journal, and which of its files can't be read.
struct Boot {
    QString id;
    qint64 from = 0, to = 0; // microseconds
};

struct Files {
    int all = 0, locked = 0, damaged = 0; // locked: this person may not read them
    bool system = false; // the log of the system is among the locked ones
};

struct Survey {
    QList<Boot> boots; // the newest first
    QStringList system, user; // services
    Files files;

    static Survey make(const QString &folder, const std::atomic<bool> *stop = nullptr);
    static Files look(const QString &folder);
};
