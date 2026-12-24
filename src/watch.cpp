// SPDX-License-Identifier: GPL-3.0-or-later
#include "watch.h"

#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDBusVariant>

using namespace Qt::StringLiterals;

namespace
{
const QString Name = u"org.freedesktop.systemd1"_s, Path = u"/org/freedesktop/systemd1"_s, Manager1 = u"org.freedesktop.systemd1.Manager"_s, Unit = u"org.freedesktop.systemd1.Unit"_s, Service = u"org.freedesktop.systemd1.Service"_s, Properties = u"org.freedesktop.DBus.Properties"_s;
}

Manager::Manager(const QDBusConnection &bus, bool user, QObject *parent)
    : QObject(parent)
    , m_bus(bus)
    , m_user(user)
{
}

void Manager::start()
{
    if (!m_bus.isConnected())
        return;
    m_bus.connect(Name, QString(), Properties, u"PropertiesChanged"_s, {Unit}, QString(), this, SLOT(changed(QDBusMessage)));
    auto *watcher = new QDBusServiceWatcher(Name, m_bus, QDBusServiceWatcher::WatchForRegistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &Manager::subscribe); // systemd started anew
    subscribe();
}

void Manager::subscribe()
{
    // First the signals and then the list, so that nothing falls in between
    m_bus.asyncCall(QDBusMessage::createMethodCall(Name, Path, Manager1, u"Subscribe"_s));
    auto call = QDBusMessage::createMethodCall(Name, Path, Manager1, u"ListUnitsByPatterns"_s);
    call << QStringList{u"failed"_s} << QStringList{u"*.service"_s};
    auto *watch = new QDBusPendingCallWatcher(m_bus.asyncCall(call), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch] {
        watch->deleteLater();
        const QDBusMessage reply = watch->reply();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
            return;
        const auto list = reply.arguments().constFirst().value<QDBusArgument>();
        list.beginArray();
        while (!list.atEnd()) {
            QString unit, description, load, active, sub, following, job;
            QDBusObjectPath path, jobPath;
            uint number;
            list.beginStructure();
            list >> unit >> description >> load >> active >> sub >> following >> path >> number >> job >> jobPath;
            list.endStructure();
            if (m_bad.contains(unit))
                continue;
            m_bad.insert(unit, u"failed"_s);
            tell(path.path(), unit, true);
        }
        list.endArray();
    });
}

QString Manager::unitOf(const QString &path) // "nginx_2eservice"
{
    const QByteArray name = path.mid(path.lastIndexOf(u'/') + 1).toLatin1();
    QByteArray out;
    for (qsizetype i = 0; i < name.size(); ++i) {
        if (name[i] == '_' && i + 2 < name.size()) {
            out += QByteArray::fromHex(name.mid(i + 1, 2));
            i += 2;
        } else {
            out += name[i];
        }
    }
    return QString::fromLatin1(out);
}

void Manager::changed(const QDBusMessage &message)
{
    const QVariantList arguments = message.arguments();
    if (arguments.size() < 2 || !message.path().endsWith("_2eservice"_L1))
        return;
    const QVariantMap values = qdbus_cast<QVariantMap>(arguments.at(1));
    const QString active = values.value(u"ActiveState"_s).toString(), sub = values.value(u"SubState"_s).toString();
    if (active.isEmpty())
        return;
    const QString path = message.path(), unit = unitOf(path);
    const QString before = m_bad.value(unit);
    // One that systemd starts again by itself is "activating" between a failure and the next try
    const bool again = active == "activating"_L1 && sub.startsWith("auto-restart"_L1);
    if (active == "failed"_L1) {
        if (before == "failed"_L1)
            return; // something else of it changed
        m_bad.insert(unit, u"failed"_s);
        if (before == "again"_L1)
            return; // the same failure: it gave up trying
        tell(path, unit, false);
    } else if (again) {
        if (!before.isEmpty() && before != "running"_L1)
            return;
        m_bad.insert(unit, u"again"_s);
        ask(path, Service, u"Result"_s, [=, this](const QVariant &result) {
            if (result.toString() == "success"_L1 && before.isEmpty())
                m_bad.remove(unit); // it ended well, and is only one that always starts again
            else if (result.toString() != "success"_L1)
                tell(path, unit, false);
        });
    } else if (active == "active"_L1) {
        if (before.isEmpty())
            return;
        m_bad.insert(unit, u"running"_s);
        Q_EMIT running(m_user, unit);
    } else if (active == "activating"_L1 && !before.isEmpty()) {
        m_bad.insert(unit, u"running"_s); // tried once more: what comes next is another failure
    } else if (active == "inactive"_L1 && !before.isEmpty()) {
        m_bad.remove(unit); // stopped, or the failure was forgotten there
        Q_EMIT running(m_user, unit);
    }
}

void Manager::ask(const QString &path, const QString &interface, const QString &property, const std::function<void(const QVariant &)> &then)
{
    auto *watch = new QDBusPendingCallWatcher(m_bus.asyncCall(QDBusMessage::createMethodCall(Name, path, Properties, u"Get"_s) << interface << property, 5000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [watch, then] {
        watch->deleteLater();
        const QVariant value = watch->reply().arguments().value(0);
        then(watch->isError() ? QVariant() : value.value<QDBusVariant>().variant());
    });
}

void Manager::tell(const QString &path, const QString &unit, bool old)
{
    // the unit may be gone by now: what isn't known stays empty
    ask(path, Unit, u"Description"_s, [=, this](const QVariant &description) {
        ask(path, Service, u"Result"_s, [=, this](const QVariant &result) {
            ask(path, Service, u"ExecMainStatus"_s, [=, this](const QVariant &status) {
                const Failure failure{m_user, unit, description.toString(), result.toString() == "success"_L1 ? QString() : result.toString(), status.toInt()};
                old ? Q_EMIT already(failure) : Q_EMIT failed(failure);
            });
        });
    });
}
