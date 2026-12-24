// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "notices.h"

#include <QDBusContext>
#include <QSettings>

// What the window and Dynamic Island see of it, and the notices of the desktop.
class Service : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroLogs")

public:
    explicit Service(QObject *parent = nullptr);
    bool claim();
    void start(const QDBusConnection &system, const QDBusConnection &session);
    static QString words(const Failure &failure); // "Ended with code 3"

public Q_SLOTS:
    Q_SCRIPTABLE QString State() const; // {notices, failures: [{user, unit, name, description, reason, at, times, old, seen, running}]}
    Q_SCRIPTABLE void SetNotices(bool on);
    Q_SCRIPTABLE void Open(bool user, const QString &unit); // the window, at the log of this service
    Q_SCRIPTABLE void Seen(bool user, const QString &unit);
    Q_SCRIPTABLE void Forget();

Q_SIGNALS:
    Q_SCRIPTABLE void Changed();

private Q_SLOTS:
    void acted(uint number, const QString &action);
    void closed(uint number, uint reason);

private:
    void tell(const QList<Failure> &failures);

    Notices m_notices;
    QSettings m_settings;
    QTimer m_later; // a service that fails all the time isn't told about all the time
    QHash<uint, Failure> m_shown;
};
