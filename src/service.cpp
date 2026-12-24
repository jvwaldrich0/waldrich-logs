// SPDX-License-Identifier: GPL-3.0-or-later
#include "service.h"
#include "text.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <cstring>

using namespace Qt::StringLiterals;

namespace
{
const QString Bell = u"org.freedesktop.Notifications"_s, BellPath = u"/org/freedesktop/Notifications"_s;
}

Service::Service(QObject *parent)
    : QObject(parent)
    , m_notices([] { return QDateTime::currentMSecsSinceEpoch(); })
    , m_settings(QSettings::defaultFormat(), QSettings::UserScope, u"vitro-logs"_s, u"vitro-logsd"_s)
{
    m_later.setSingleShot(true);
    m_later.setInterval(500);
    connect(&m_later, &QTimer::timeout, this, &Service::Changed);
    connect(&m_notices, &Notices::changed, this, [this] {
        if (!m_later.isActive())
            m_later.start();
    });
    connect(&m_notices, &Notices::tell, this, &Service::tell);
}

bool Service::claim()
{
    auto bus = QDBusConnection::sessionBus();
    return bus.isConnected() && bus.registerObject(u"/Logs"_s, this, QDBusConnection::ExportScriptableContents) && bus.registerService(QStringLiteral(APP_ID));
}

void Service::start(const QDBusConnection &system, const QDBusConnection &session)
{
    auto bus = QDBusConnection::sessionBus();
    bus.connect(Bell, BellPath, Bell, u"ActionInvoked"_s, this, SLOT(acted(uint, QString)));
    bus.connect(Bell, BellPath, Bell, u"NotificationClosed"_s, this, SLOT(closed(uint, uint)));
    for (const bool user : {false, true}) {
        auto *manager = new Manager(user ? session : system, user, this);
        connect(manager, &Manager::already, &m_notices, &Notices::already);
        connect(manager, &Manager::failed, &m_notices, &Notices::failed);
        connect(manager, &Manager::running, &m_notices, &Notices::running);
        manager->start();
    }
}

QString Service::words(const Failure &failure)
{
    const QString &r = failure.result;
    if (r == "exit-code"_L1)
        return tr("It ended with code %1.").arg(failure.status);
    if (r == "signal"_L1 || r == "core-dump"_L1) {
        const char *name = sigabbrev_np(failure.status);
        return (r == "signal"_L1 ? tr("It was ended by a signal (%1).") : tr("It crashed (%1).")).arg(name ? u"SIG"_s + QString::fromLatin1(name) : QString::number(failure.status));
    }
    if (r == "timeout"_L1)
        return tr("It took too long to start or to stop.");
    if (r == "oom-kill"_L1)
        return tr("There was no memory left, and it was ended.");
    if (r == "watchdog"_L1)
        return tr("It didn't answer any more.");
    if (r == "start-limit-hit"_L1)
        return tr("It failed too many times in a row.");
    if (r == "resources"_L1)
        return tr("The system couldn't give it what it needs.");
    return {};
}

QString Service::State() const
{
    QJsonArray failures;
    for (const Notices::Row &row : m_notices.rows())
        failures.append(QJsonObject{{u"user"_s, row.failure.user}, {u"unit"_s, row.failure.unit}, {u"description"_s, Text::safe(row.failure.description, false)}, {u"reason"_s, words(row.failure)}, {u"at"_s, row.at}, {u"times"_s, row.times}, {u"old"_s, row.old}, {u"seen"_s, row.seen}, {u"running"_s, row.running}});
    return QString::fromUtf8(QJsonDocument(QJsonObject{{u"notices"_s, m_settings.value(u"notices"_s, true).toBool()}, {u"failures"_s, failures}}).toJson(QJsonDocument::Compact));
}

void Service::SetNotices(bool on)
{
    m_settings.setValue(u"notices"_s, on);
    m_settings.sync();
    Q_EMIT Changed();
}

void Service::Open(bool user, const QString &unit)
{
    const QString window = QStringLiteral(APP_ID) + u".Window"_s;
    QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(window, u"/Window"_s, window, u"Show"_s) << user << unit);
    m_notices.saw(user, unit);
}

void Service::Seen(bool user, const QString &unit)
{
    m_notices.saw(user, unit);
}

void Service::Forget()
{
    m_notices.forget();
}

void Service::tell(const QList<Failure> &failures)
{
    if (!m_settings.value(u"notices"_s, true).toBool())
        return;
    const Failure one = failures.constFirst();
    const auto name = [](const Failure &failure) { return failure.unit.chopped(8); }; // without .service
    QString title = tr("%1 failed").arg(name(one)), text = one.description.isEmpty() || one.description == one.unit ? words(one) : (one.description + u". "_s + words(one)).trimmed();
    if (failures.size() > 1) {
        QStringList names;
        for (const Failure &failure : failures.first(qMin(failures.size(), 5)))
            names << name(failure);
        title = tr("%n service(s) failed", "", int(failures.size()));
        text = names.join(u", "_s) + (failures.size() > 5 ? u"…"_s : QString());
    }
    auto call = QDBusMessage::createMethodCall(Bell, BellPath, Bell, u"Notify"_s);
    const QVariantMap hints{{u"desktop-entry"_s, QStringLiteral(APP_ID)}, {u"urgency"_s, QVariant::fromValue(uchar(1))}, {u"category"_s, u"x-vitro.logs"_s}};
    const QString open = failures.size() > 1 ? tr("Open the logs") : tr("Open its log");
    call << u"Vitro Logs"_s << 0u << QStringLiteral(APP_ID) << Text::safe(title, false) << Text::safe(text, false).toHtmlEscaped() << QStringList{u"default"_s, open, u"open"_s, open} << hints << -1;
    auto *watch = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 10000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [=, this] {
        const QDBusPendingReply<uint> reply = *watch;
        watch->deleteLater();
        if (!reply.isError())
            m_shown.insert(reply.value(), failures.size() > 1 ? Failure() : one);
    });
}

void Service::acted(uint number, const QString &)
{
    const auto it = m_shown.constFind(number);
    if (it != m_shown.cend())
        Open(it->user, it->unit); // several of them: the window with the list
}

void Service::closed(uint number, uint)
{
    m_shown.remove(number);
}
