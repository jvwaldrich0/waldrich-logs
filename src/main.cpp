// SPDX-License-Identifier: GPL-3.0-or-later
#include "logs.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTranslator>
#include <cstdio>
#include <unistd.h>

using namespace Qt::StringLiterals;

// There is one window for the log of this computer. The service and a second start ask it to show itself.
class Door : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroLogs.Window")

public:
    using QObject::QObject;

public Q_SLOTS:
    Q_SCRIPTABLE void Show(bool user, const QString &unit) { Q_EMIT asked(user, unit); } // everything without a unit

Q_SIGNALS:
    void asked(bool user, const QString &unit);
};

int main(int argc, char *argv[])
{
    if (geteuid() == 0) {
        fputs("Vitro Logs doesn't run as root: it doesn't need to.\n", stderr);
        return 1;
    }
    QApplication app(argc, argv); // the file dialog of KDE is only for programs with widgets
    app.setOrganizationName(u"vitro-logs"_s);
    app.setApplicationName(u"vitro-logs"_s);
    app.setApplicationVersion(QStringLiteral(APP_VERSION));
    app.setDesktopFileName(QStringLiteral(APP_ID));
    app.setApplicationDisplayName(u"Vitro Logs"_s);
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral(APP_ID), QIcon(u":/icon.svg"_s)));

    QTranslator plurals, translator;
    if (plurals.load(u":/i18n/vitro-logs_en.qm"_s)) // "1 line", "2 lines"
        app.installTranslator(&plurals);
    if (translator.load(QLocale(), u"vitro-logs"_s, u"_"_s, u":/i18n"_s))
        app.installTranslator(&translator);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption unit(u"unit"_s, u"Show the log of this service of the system"_s, u"name"_s), userUnit(u"user-unit"_s, u"Show the log of this service of yours"_s, u"name"_s),
        directory({u"D"_s, u"directory"_s}, u"Read the journal files of this folder, like those of another computer"_s, u"folder"_s);
    parser.addOptions({unit, userUnit, directory});
    parser.process(app);
    const bool user = parser.isSet(userUnit);
    QString service = parser.value(user ? userUnit : unit);
    if (!service.isEmpty() && !service.contains(u'.'))
        service += u".service"_s;
    const QString folder = parser.isSet(directory) ? QDir(parser.value(directory)).absolutePath() : QString();
    if (!folder.isEmpty() && !QDir(folder).isReadable()) {
        fprintf(stderr, "This folder can't be read: %s\n", qPrintable(folder));
        return 1;
    }

    Door door;
    if (folder.isEmpty()) {
        const QString name = QStringLiteral(APP_ID) + u".Window"_s;
        auto bus = QDBusConnection::sessionBus();
        bus.registerObject(u"/Window"_s, &door, QDBusConnection::ExportScriptableContents);
        if (bus.isConnected() && !bus.registerService(name)) {
            bus.call(QDBusMessage::createMethodCall(name, u"/Window"_s, name, u"Show"_s) << user << service);
            return 0;
        }
    }
    Journal::guard();
    Logs logs(folder);
    logs.choose({{u"where"_s, service.isEmpty() ? u"any"_s : user ? u"user"_s : u"system"_s}, {u"unit"_s, service}}); // it reads while the window is made

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.setInitialProperties({{u"logs"_s, QVariant::fromValue(&logs)}});
    engine.loadFromModule("VitroLogs", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    QObject::connect(&door, &Door::asked, &app, [&](bool user, const QString &unit) { QMetaObject::invokeMethod(engine.rootObjects().constFirst(), "come", QVariant(user), QVariant(unit)); });
    return app.exec();
}

#include "main.moc"
