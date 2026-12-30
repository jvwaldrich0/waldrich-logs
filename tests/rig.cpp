// SPDX-License-Identifier: GPL-3.0-or-later
// waldrich-logs-rig [failed services]: systemd and the desktop, imitated on private buses, to try the window and the service by hand.
// Says what the desktop is asked to show, and does what it reads: "fail UNIT", "start UNIT", "click NUMBER ACTION".
#include "desk.h"

#include <QCoreApplication>
#include <QDBusAbstractAdaptor>
#include <QSocketNotifier>
#include <iostream>

class Plasma : public QDBusAbstractAdaptor // the way Plasma lets others answer a notice
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.NotificationManager")

public:
    explicit Plasma(QObject *parent) : QDBusAbstractAdaptor(parent) {}

public Q_SLOTS:
    void InvokeAction(uint number, const QString &action) { Q_EMIT static_cast<Desktop *>(parent())->ActionInvoked(number, action); }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    qDBusRegisterMetaType<Listed>();
    qDBusRegisterMetaType<QList<Listed>>();
    Systemd systemd(QDBusConnection::systemBus());
    for (int i = 1; i < argc; ++i)
        systemd.units[QString::fromLocal8Bit(argv[i])] = {u"A service of the story"_s, u"failed"_s, u"failed"_s, u"exit-code"_s, 1};
    Systemd own(QDBusConnection::sessionBus());
    Desktop desktop;
    new Plasma(&desktop);
    auto session = QDBusConnection::sessionBus();
    session.registerObject(u"/org/freedesktop/Notifications"_s, &desktop, QDBusConnection::ExportScriptableContents | QDBusConnection::ExportAdaptors);
    session.registerService(u"org.freedesktop.Notifications"_s);
    QObject::connect(&desktop, &Desktop::asked, &app, [&] { std::cout << "notice " << desktop.all.size() << ": " << qPrintable(desktop.all.last().title) << " | " << qPrintable(desktop.all.last().text) << " | " << qPrintable(desktop.all.last().actions.join(u',')) << std::endl; });
    QSocketNotifier in(0, QSocketNotifier::Read);
    QObject::connect(&in, &QSocketNotifier::activated, &app, [&] {
        std::string line;
        if (!std::getline(std::cin, line))
            return in.setEnabled(false);
        const QStringList words = QString::fromStdString(line).split(u' ');
        if (words.size() < 2)
            return;
        if (words[0] == "fail"_L1)
            systemd.fail(words[1]);
        else if (words[0] == "start"_L1)
            systemd.say(words[1], u"active"_s, u"running"_s);
        else if (words[0] == "click"_L1 && words.size() == 3)
            Q_EMIT desktop.ActionInvoked(words[1].toUInt(), words[2]);
    });
    return app.exec();
}

#include "rig.moc"
