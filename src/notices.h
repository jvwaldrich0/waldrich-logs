// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "watch.h"

#include <QJsonObject>
#include <QTimer>
#include <functional>

// Remembers what failed, and decides when it is worth a notice:
//  - the first failure of a service (or of its family, see Text::family) makes one. While it goes on failing there is no other, until it was quiet for an hour;
//  - what fails together is told together, and there is at most one notice in a minute.
class Notices : public QObject
{
    Q_OBJECT

public:
    using Clock = std::function<qint64()>; // milliseconds, of the wall
    static constexpr qint64 Quiet = 60 * 60 * 1000, Together = 1500, Apart = 60 * 1000;
    static constexpr int Most = 50;

    explicit Notices(Clock clock, QObject *parent = nullptr);
    struct Row {
        Failure failure;
        qint64 at = 0; // of the last time
        int times = 1;
        bool old = false; // it had failed before this started
        bool seen = false;
        bool running = false; // by now
    };
    const QList<Row> &rows() const { return m_rows; } // the newest first

    void already(const Failure &failure);
    void failed(const Failure &failure);
    void running(bool user, const QString &unit);
    void saw(bool user, const QString &unit); // everything without a unit
    void forget();
    void check(); // whether it is time

Q_SIGNALS:
    void changed();
    void tell(const QList<Failure> &failures);

private:
    Row *find(bool user, const QString &unit);

    Clock m_clock;
    QList<Row> m_rows;
    QList<Failure> m_new;
    QHash<QString, qint64> m_last; // when each one failed the last time
    qint64 m_told = 0;
    QTimer m_timer;
};
