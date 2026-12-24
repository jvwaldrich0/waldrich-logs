// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QHash>
#include <QObject>
#include <QSet>

// A service that failed.
struct Failure {
    bool user = false; // of the person's own manager, not of the system
    QString unit, description;
    QString result; // of systemd: exit-code, signal, core-dump, timeout, oom-kill, watchdog, start-limit-hit...
    int status = 0; // the exit code or the signal
};

// Listens to one manager of systemd, the one of the system or the one of the person. Its signals say when a service fails: nothing is asked in between.
class Manager : public QObject
{
    Q_OBJECT

public:
    Manager(const QDBusConnection &bus, bool user, QObject *parent = nullptr);
    void start();

Q_SIGNALS:
    void already(const Failure &failure); // before this started
    void failed(const Failure &failure);
    void running(bool user, const QString &unit); // one that had failed

private Q_SLOTS:
    void changed(const QDBusMessage &message);
    void subscribe();

private:
    void ask(const QString &path, const QString &interface, const QString &property, const std::function<void(const QVariant &)> &then);
    void tell(const QString &path, const QString &unit, bool old);
    static QString unitOf(const QString &path);

    QDBusConnection m_bus;
    const bool m_user;
    QHash<QString, QString> m_bad; // unit -> its last state, of those that failed
};
