// SPDX-License-Identifier: GPL-3.0-or-later
// The notices of what fails, with imitations of systemd and of the desktop on two private buses.
#include "desk.h"
#include "service.h"

#include <QDBusConnectionInterface>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <csignal>

using namespace Qt::StringLiterals;

class Window : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroLogs.Window")

public:
    QStringList shown;

public Q_SLOTS:
    Q_SCRIPTABLE void Show(bool user, const QString &unit) { shown << (user ? u"user "_s : u"system "_s) + unit; }
};

class TestWatch : public QObject
{
    Q_OBJECT

    QProcess m_daemon;
    QString m_address;
    int m_number = 0;
    QDBusConnection other(const char *what) // a connection of its own, as another program would have
    {
        const QString name = QLatin1String(what) + QString::number(++m_number);
        return qstrcmp(what, "system") ? QDBusConnection::connectToBus(QDBusConnection::SessionBus, name) : QDBusConnection::connectToBus(m_address, name);
    }
    static QJsonObject state(const Service &service) { return QJsonDocument::fromJson(service.State().toUtf8()).object(); }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY2(!QDBusConnection::sessionBus().interface()->isServiceRegistered(Name), "this has to run on a bus of its own (see CMakeLists.txt)");
        m_daemon.start(u"dbus-daemon"_s, {u"--config-file="_s + QStringLiteral(BUS_CONF), u"--print-address"_s, u"--nofork"_s});
        QVERIFY(m_daemon.waitForReadyRead(5000));
        m_address = QString::fromUtf8(m_daemon.readLine()).trimmed();
        qDBusRegisterMetaType<Listed>();
        qDBusRegisterMetaType<QList<Listed>>();
    }
    void cleanupTestCase()
    {
        m_daemon.kill();
        m_daemon.waitForFinished();
    }

    void tellsWhatFails()
    {
        Systemd system(other("system")), session(other("session"));
        system.units = {{u"old.service"_s, {u"Broken for days"_s, u"failed"_s, u"failed"_s, u"exit-code"_s, 2}}, {u"back-up@home.service"_s, {u"Nightly <b>copy</b>"_s}}, {u"fine.service"_s, {}}, {u"x.mount"_s, {u"A disk"_s, u"failed"_s, u"failed"_s, u"exit-code"_s, 32}}};
        session.units = {{u"sync.service"_s, {u"sync.service"_s}}};
        Desktop desktop;
        Window window;
        auto shell = other("session");
        QVERIFY(shell.registerObject(u"/org/freedesktop/Notifications"_s, &desktop, QDBusConnection::ExportScriptableContents) && shell.registerService(u"org.freedesktop.Notifications"_s));
        QVERIFY(shell.registerObject(u"/Window"_s, &window, QDBusConnection::ExportScriptableContents) && shell.registerService(QStringLiteral(APP_ID) + u".Window"_s));

        Service service;
        service.SetNotices(true);
        QSignalSpy changed(&service, &Service::Changed);
        service.start(other("system"), other("session"));
        QTRY_COMPARE(state(service)["failures"_L1].toArray().size(), 1); // what had failed before is in the list
        QVERIFY(system.subscribed == 1 && session.subscribed == 1);
        const QJsonObject old = state(service)["failures"_L1].toArray().at(0).toObject();
        QCOMPARE(old["unit"_L1].toString(), u"old.service"_s);
        QVERIFY(old["old"_L1].toBool() && old["seen"_L1].toBool());
        QTest::qWait(2000);
        QVERIFY(desktop.all.isEmpty()); // and nobody is told

        // of the system, with its reason, and nothing in it is obeyed
        system.fail(u"back-up@home.service"_s, u"exit-code"_s, 3);
        QTRY_COMPARE(desktop.all.size(), 1);
        QCOMPARE(desktop.all[0].title, u"back-up@home failed"_s);
        QCOMPARE(desktop.all[0].text, u"Nightly &lt;b&gt;copy&lt;/b&gt;. It ended with code 3."_s);
        QCOMPARE(desktop.all[0].hints.value(u"desktop-entry"_s).toString(), QStringLiteral(APP_ID));
        // one click opens its log
        Q_EMIT desktop.ActionInvoked(77, u"default"_s); // of another program
        Q_EMIT desktop.ActionInvoked(1, u"default"_s);
        QTRY_COMPARE(window.shown, QStringList{u"system back-up@home.service"_s});
        const QJsonObject row = state(service)["failures"_L1].toArray().at(0).toObject();
        QVERIFY(row["seen"_L1].toBool() && !row["old"_L1].toBool() && !row["running"_L1].toBool());
        QVERIFY(!changed.isEmpty());

        // it works again
        system.say(u"back-up@home.service"_s, u"active"_s, u"running"_s);
        QTRY_VERIFY(state(service)["failures"_L1].toArray().at(0)["running"_L1].toBool());
        // the units that don't fail cost no question
        const int asked = system.asked;
        for (int i = 0; i < 50; ++i) {
            system.say(u"fine.service"_s, u"activating"_s, u"start"_s);
            system.say(u"fine.service"_s, u"active"_s, u"running"_s);
            system.say(u"fine.service"_s, u"inactive"_s, u"dead"_s);
        }
        system.say(u"x.mount"_s, u"failed"_s, u"failed"_s);
        QTest::qWait(300);
        QCOMPARE(system.asked, asked);
        QCOMPARE(state(service)["failures"_L1].toArray().size(), 2);

        // of the person: the next notice waits for its minute, and is in the list at once
        session.fail(u"sync.service"_s, u"core-dump"_s, SIGSEGV);
        QTRY_COMPARE(state(service)["failures"_L1].toArray().size(), 3);
        const QJsonObject own = state(service)["failures"_L1].toArray().at(0).toObject();
        QVERIFY(own["user"_L1].toBool());
        QCOMPARE(own["reason"_L1].toString(), u"It crashed (SIGSEGV)."_s);
        QCOMPARE(desktop.all.size(), 1);

        service.SetNotices(false);
        QCOMPARE(state(service)["notices"_L1].toBool(), false);
        service.Forget();
        QVERIFY(state(service)["failures"_L1].toArray().isEmpty());
    }

    void aServiceThatStartsAgainByItself()
    {
        Systemd system(other("system"));
        system.units = {{u"loop.service"_s, {u"Loop"_s}}, {u"tidy.service"_s, {u"Tidy"_s}}};
        Manager manager(other("system"), false);
        QSignalSpy failed(&manager, &Manager::failed), running(&manager, &Manager::running);
        manager.start();
        QTRY_COMPARE(system.subscribed, 1);
        QTest::qWait(100);
        // it ended well, and is only started once more
        system.say(u"tidy.service"_s, u"activating"_s, u"auto-restart"_s);
        system.say(u"tidy.service"_s, u"active"_s, u"running"_s);
        // systemd may put "failed" and "auto-restart" together, and only the last one is said
        system.units[u"loop.service"_s].result = u"signal"_s;
        system.units[u"loop.service"_s].status = 9;
        for (int i = 0; i < 5; ++i) {
            if (i % 2)
                system.say(u"loop.service"_s, u"failed"_s, u"failed-before-auto-restart"_s);
            system.say(u"loop.service"_s, u"activating"_s, u"auto-restart"_s);
            system.say(u"loop.service"_s, u"activating"_s, u"start"_s);
            system.say(u"loop.service"_s, u"active"_s, u"running"_s);
            QTest::qWait(30);
        }
        system.fail(u"loop.service"_s, u"start-limit-hit"_s);
        system.say(u"loop.service"_s, u"failed"_s, u"failed"_s); // something else of it changed
        QTRY_COMPARE(failed.size(), 6);
        QTest::qWait(100);
        QCOMPARE(failed.size(), 6);
        for (const auto &one : std::as_const(failed))
            QCOMPARE(one[0].value<Failure>().unit, u"loop.service"_s);
        QCOMPARE(std::count_if(running.cbegin(), running.cend(), [](const auto &one) { return one[1].toString() == "loop.service"_L1; }), 5);
        // systemd itself started anew: it is asked to tell once more
        system.bus.unregisterService(Name);
        system.bus.registerService(Name);
        QTRY_COMPARE(system.subscribed, 2);
    }

    void noFlood()
    {
        qint64 now = 1'766'500'000'000;
        Notices notices([&] { return now; });
        QList<QStringList> told;
        connect(&notices, &Notices::tell, this, [&](const QList<Failure> &all) {
            QStringList names;
            for (const Failure &one : all)
                names << one.unit;
            told << names;
        });
        const auto fail = [&](const char *unit) { notices.failed({false, QLatin1String(unit), {}, u"exit-code"_s, 1}); };
        // every ten seconds, for a day
        for (int i = 0; i < 8640; ++i) {
            fail("loop.service");
            notices.check();
            now += 10'000;
        }
        QCOMPARE(told.size(), 1);
        QCOMPARE(notices.rows().size(), 1);
        QCOMPARE(notices.rows()[0].times, 8640);
        // of a new name each time: for a person it is the same one
        for (int i = 0; i < 500; ++i) {
            fail(qPrintable(u"systemd-coredump@%1-%2-0.service"_s.arg(i).arg(i * 7)));
            notices.check();
            now += 1000;
        }
        QCOMPARE(told.size(), 2);
        QCOMPARE(notices.rows().size(), 2);
        QCOMPARE(notices.rows()[0].times, 500);
        QCOMPARE(notices.rows()[0].failure.unit, u"systemd-coredump@499-3493-0.service"_s); // the last one, to open its log
        told.removeLast();
        // quiet for an hour, then once more
        now += Notices::Quiet;
        fail("loop.service");
        notices.check();
        QCOMPARE(told.size(), 2);
        // every night: each time
        for (int i = 0; i < 3; ++i) {
            now += 24 * 3600'000;
            fail("backup.service");
            notices.check();
        }
        QCOMPARE(told.size(), 5);
        // many at once are one notice
        now += 3600'000;
        for (int i = 0; i < 30; ++i)
            fail(qPrintable(u"unit%1.service"_s.arg(i)));
        notices.check();
        QCOMPARE(told.size(), 6);
        QCOMPARE(told.constLast().size(), 30);
        // the list has a limit, and so has the memory
        for (int i = 0; i < 1000; ++i)
            fail(qPrintable(u"other%1.service"_s.arg(i)));
        QCOMPARE(notices.rows().size(), Notices::Most);
    }

    void together() // by its own clock
    {
        Notices notices([] { return QDateTime::currentMSecsSinceEpoch(); });
        QSignalSpy tell(&notices, &Notices::tell);
        for (const auto &unit : {u"a.service"_s, u"b.service"_s, u"c.service"_s}) {
            notices.failed({true, unit, {}, {}, 0});
            QTest::qWait(100);
        }
        QVERIFY(tell.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(tell.size(), 1, 3000);
        QCOMPARE(tell[0][0].value<QList<Failure>>().size(), 3);
        notices.failed({true, u"d.service"_s, {}, {}, 0});
        QTest::qWait(Notices::Together + 500);
        QCOMPARE(tell.size(), 1); // not in the same minute
    }
};

QTEST_GUILESS_MAIN(TestWatch)
#include "tst_watch.moc"
