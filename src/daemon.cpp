// SPDX-License-Identifier: GPL-3.0-or-later
// The service that says when another one fails. It reads no log.
#include "service.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QLocale>
#include <QTranslator>

using namespace Qt::StringLiterals;

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(u"waldrich-logsd"_s);
    app.setApplicationVersion(QStringLiteral(APP_VERSION));
    QTranslator plurals, translator;
    if (plurals.load(u":/i18n/waldrich-logs_en.qm"_s)) // "1 service", "2 services"
        app.installTranslator(&plurals);
    if (translator.load(QLocale(), u"waldrich-logs"_s, u"_"_s, u":/i18n"_s))
        app.installTranslator(&translator);
    QCommandLineParser parser;
    parser.setApplicationDescription(u"Tells when a service of systemd fails, for Waldrich Logs"_s);
    parser.addHelpOption();
    parser.addVersionOption();
    parser.process(app);

    Service service;
    if (!service.claim()) {
        qWarning("There is no session bus, or another program has the name " APP_ID);
        return 1;
    }
    service.start(QDBusConnection::systemBus(), QDBusConnection::sessionBus());
    return app.exec();
}
