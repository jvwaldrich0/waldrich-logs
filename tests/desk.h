// SPDX-License-Identifier: GPL-3.0-or-later
// Imitations of systemd and of the desktop, for private buses.
#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusVirtualObject>
#include <QMap>

using namespace Qt::StringLiterals;

struct Listed { // of ListUnitsByPatterns
    QString unit, description, load, active, sub, following;
    QDBusObjectPath path;
    uint job = 0;
    QString jobType;
    QDBusObjectPath jobPath;
};
Q_DECLARE_METATYPE(Listed)
inline QDBusArgument &operator<<(QDBusArgument &a, const Listed &u)
{
    a.beginStructure();
    a << u.unit << u.description << u.load << u.active << u.sub << u.following << u.path << u.job << u.jobType << u.jobPath;
    a.endStructure();
    return a;
}
inline const QDBusArgument &operator>>(const QDBusArgument &a, Listed &) { return a; }

inline const QString Name = u"org.freedesktop.systemd1"_s, Root = u"/org/freedesktop/systemd1"_s;

class Systemd : public QDBusVirtualObject
{
public:
    struct Unit { QString description, active = u"active"_s, sub = u"running"_s, result = u"success"_s; int status = 0; };
    QMap<QString, Unit> units;
    int subscribed = 0, asked = 0;
    QDBusConnection bus;

    explicit Systemd(const QDBusConnection &to)
        : bus(to)
    {
        bus.registerVirtualObject(Root, this, QDBusConnection::SubPath);
        bus.registerService(Name);
    }
    ~Systemd() override
    {
        bus.unregisterService(Name);
        bus.unregisterObject(Root, QDBusConnection::UnregisterTree);
    }
    static QString path(const QString &unit)
    {
        QString out = Root + u"/unit/"_s;
        for (const char c : unit.toLatin1())
            out += isalnum(uchar(c)) ? QString(QLatin1Char(c)) : u"_%1"_s.arg(uint(uchar(c)), 2, 16, QChar(u'0'));
        return out;
    }
    void say(const QString &unit, const QString &active, const QString &sub)
    {
        units[unit].active = active;
        units[unit].sub = sub;
        auto signal = QDBusMessage::createSignal(path(unit), u"org.freedesktop.DBus.Properties"_s, u"PropertiesChanged"_s);
        signal << u"org.freedesktop.systemd1.Unit"_s << QVariantMap{{u"ActiveState"_s, active}, {u"SubState"_s, sub}, {u"StateChangeTimestamp"_s, 1ULL}} << QStringList();
        bus.send(signal);
    }
    void fail(const QString &unit, const QString &result = u"exit-code"_s, int status = 1)
    {
        units[unit].result = result;
        units[unit].status = status;
        say(unit, u"failed"_s, u"failed"_s);
    }
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &) override
    {
        if (message.member() == "Subscribe"_L1) {
            ++subscribed;
            return bus.send(message.createReply());
        }
        if (message.member() == "ListUnitsByPatterns"_L1) {
            QList<Listed> out;
            for (auto it = units.cbegin(); it != units.cend(); ++it)
                if (message.arguments().at(0).toStringList().contains(it->active) && it.key().endsWith(".service"_L1))
                    out << Listed{it.key(), it->description, u"loaded"_s, it->active, it->sub, {}, QDBusObjectPath(path(it.key())), 0, {}, QDBusObjectPath(u"/"_s)};
            return bus.send(message.createReply(QVariant::fromValue(out)));
        }
        if (message.member() == "Get"_L1) {
            ++asked;
            for (auto it = units.cbegin(); it != units.cend(); ++it)
                if (path(it.key()) == message.path()) {
                    const QString what = message.arguments().at(1).toString();
                    const QVariant value = what == "Description"_L1 ? QVariant(it->description) : what == "Result"_L1 ? QVariant(it->result) : QVariant(it->status);
                    return bus.send(message.createReply(QVariant::fromValue(QDBusVariant(value))));
                }
            return bus.send(message.createErrorReply(QDBusError::UnknownObject, u"gone"_s));
        }
        return false;
    }
};

class Desktop : public QObject // shows the notices
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
    struct Notice { QString title, text; QStringList actions; QVariantMap hints; };
    QList<Notice> all;

public Q_SLOTS:
    Q_SCRIPTABLE uint Notify(const QString &, uint, const QString &, const QString &title, const QString &text, const QStringList &actions, const QVariantMap &hints, int)
    {
        all << Notice{title, text, actions, hints};
        Q_EMIT asked();
        return uint(all.size());
    }

Q_SIGNALS:
    void asked();
    Q_SCRIPTABLE void ActionInvoked(uint number, const QString &action);
    Q_SCRIPTABLE void NotificationClosed(uint number, uint reason);
};
