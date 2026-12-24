// SPDX-License-Identifier: GPL-3.0-or-later
// The reading of the journal, beside journalctl on the same files. All of them are made here, with invented lines.
#include "reel.h"
#include "sample.h"
#include "saver.h"
#include "survey.h"
#include "text.h"

#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <unistd.h>

using namespace Qt::StringLiterals;

static constexpr qint64 Then = 1'766'500'000'000'000; // December 2025

static QByteArray journalctl(const QString &folder, const QStringList &arguments) // or of one file
{
    QProcess p;
    p.start(u"journalctl"_s, QStringList{folder.endsWith(".journal"_L1) ? u"--file"_s : u"-D"_s, folder, u"--no-pager"_s, u"-q"_s} + arguments);
    p.waitForFinished(60000);
    return p.readAllStandardOutput();
}

static QByteArrayList cursors(const QString &folder, const QStringList &arguments)
{
    QByteArrayList out;
    const QByteArray all = journalctl(folder, QStringList{u"-o"_s, u"json"_s, u"--output-fields=SAMPLE"_s} + arguments);
    for (const QByteArray &line : all.split('\n'))
        if (!line.isEmpty())
            out << QJsonDocument::fromJson(line)["__CURSOR"_L1].toString().toLatin1();
    return out;
}

// A reel without its thread: everything is answered at once
struct Reading {
    Reel reel;
    QList<Page> pages;
    QByteArray last;
    int run = 0;
    Reading(Reel::Way way, const QString &folder)
        : reel(way, folder)
    {
        QObject::connect(&reel, &Reel::read, [this](const Page &page) { pages << page; });
        QObject::connect(&reel, &Reel::started, [this](int, const QByteArray &cursor, qint64, qint64) { last = cursor; });
    }
    void start(const Filter &filter, const Place &place) { reel.start(run = reel.next(), filter, place); }
    QByteArrayList take(int step = 97) // until the end
    {
        QByteArrayList out;
        for (bool end = false; !end;) {
            pages.clear();
            reel.more(run, step);
            for (const Page &page : std::as_const(pages)) {
                for (const Line &line : page.lines)
                    out << line.cursor;
                end = page.end;
            }
            if (pages.isEmpty())
                break;
        }
        return out;
    }
};

static QByteArrayList backwards(QByteArrayList list)
{
    std::reverse(list.begin(), list.end());
    return list;
}

class TestJournal : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString at(const QString &name) const { return m_dir.filePath(name); }
    QString copy(const QString &name) // of the big one
    {
        QDir().mkpath(at(name));
        const QStringList all = QDir(at(u"many"_s)).entryList(QDir::Files);
        for (const QString &file : all)
            QFile::copy(at(u"many/"_s + file), at(name + u'/' + file));
        return at(name);
    }

private Q_SLOTS:
    void initTestCase()
    {
        Journal::guard();
        QDir().mkpath(at(u"many"_s));
        {
            Sample sample(at(u"many/system.journal"_s));
            QVERIFY(sample.good());
            sample.many(60000, Then);
        }
        QVERIFY2(QDir(at(u"many"_s)).entryList(QDir::Files).size() > 3, "systemd-journal-remote is needed, one that knows --max-file-size");
    }

    // ---- The same choices, the same lines
    void filters_data()
    {
        QTest::addColumn<Filter>("filter");
        QTest::addColumn<QStringList>("arguments");
        const auto row = [](const char *name, Filter filter, const QStringList &arguments) { QTest::newRow(name) << filter << arguments; };
        const auto time = [](qint64 at) { return u"@%1.%2"_s.arg(at / 1000000).arg(at % 1000000, 6, 10, QChar(u'0')); };
        const qint64 a = Then + 3'000'000'000, b = Then + 7'000'000'000;
        const QString boot = QString::fromLatin1(Sample::boot(2));
        row("all", {}, {});
        for (int p : {0, 2, 3, 4, 6})
            row(qPrintable(u"priority %1"_s.arg(p)), {.priority = p}, {u"-p"_s, QString::number(p)});
        row("system unit", {.where = Filter::System, .unit = u"nginx.service"_s}, {u"-u"_s, u"nginx.service"_s});
        row("system unit with a sign", {.where = Filter::System, .unit = u"cron@daily.service"_s}, {u"-u"_s, u"cron@daily.service"_s});
        row("system unit nobody knows", {.where = Filter::System, .unit = u"nothing.service"_s}, {u"-u"_s, u"nothing.service"_s});
        row("user unit", {.where = Filter::User, .unit = u"photo-sync.service"_s}, {u"--user-unit"_s, u"photo-sync.service"_s});
        row("user unit, in other words", {.where = Filter::User, .unit = u"plasma-kwin_x11.service"_s}, {u"--user-unit"_s, u"plasma-kwin_x11.service"_s});
        row("kernel", {.where = Filter::Kernel}, {u"-k"_s, u"-b"_s, u"all"_s});
        row("boot", {.boot = boot}, {u"-b"_s, boot});
        row("since", {.since = a}, {u"--since"_s, time(a)});
        row("until", {.until = b}, {u"--until"_s, time(b)});
        row("from one time to another", {.since = a, .until = b}, {u"--since"_s, time(a), u"--until"_s, time(b)});
        row("a time before all", {.until = Then - 5}, {u"--until"_s, time(Then - 5)});
        row("a time after all", {.since = Then * 2}, {u"--since"_s, time(Then * 2)});
        row("text", {.text = u"took 77 MS"_s}, {u"--grep"_s, u"took 77 ms"_s, u"--case-sensitive=no"_s});
        row("text that is no pattern", {.text = u"usb 1-3: new"_s}, {u"--grep"_s, u"\\Qusb 1-3: new\\E"_s, u"--case-sensitive=no"_s});
        row("text with accents", {.text = u"OPERAÇÃO NÚMERO 12"_s}, {u"--grep"_s, u"operação número 12"_s, u"--case-sensitive=no"_s});
        row("text of nobody", {.text = u"no such words"_s}, {u"--grep"_s, u"no such words"_s});
        row("everything at once", {.where = Filter::System, .unit = u"sshd.service"_s, .priority = 4, .boot = boot, .since = a, .until = b, .text = u"client 1"_s},
            {u"-u"_s, u"sshd.service"_s, u"-p"_s, u"4"_s, u"-b"_s, boot, u"--since"_s, time(a), u"--until"_s, time(b), u"--grep"_s, u"client 1"_s, u"--case-sensitive=no"_s});
    }
    void filters()
    {
        QFETCH(Filter, filter);
        QFETCH(QStringList, arguments);
        const QString folder = at(u"many"_s);
        const QByteArrayList wanted = cursors(folder, arguments);
        const QByteArray name = QTest::currentDataTag();
        if (!name.contains("nobody") && !name.contains("time ") && name != "priority 0")
            QVERIFY2(!wanted.isEmpty(), "journalctl found nothing: the test says nothing");

        Reading down(Reel::Down, folder);
        down.start(filter, {Place::Time, qMax(filter.since, 1)});
        QCOMPARE(down.take(), wanted);

        Reading up(Reel::Up, folder);
        up.start(filter, filter.until ? Place{Place::Time, filter.until + 1} : Place{Place::Cursor, 0, down.last, true});
        QCOMPARE(up.take(), backwards(wanted));
    }

    // From any line, both ways: together they are everything, and the line itself only when it is asked for
    void fromAnyLine()
    {
        const QString folder = at(u"many"_s);
        const QByteArrayList all = cursors(folder, {u"-u"_s, u"nginx.service"_s});
        const Filter filter{.where = Filter::System, .unit = u"nginx.service"_s};
        Reading up(Reel::Up, folder), down(Reel::Down, folder);
        for (qsizetype i : {qsizetype(0), qsizetype(1), all.size() / 3, all.size() / 2, all.size() - 1}) {
            up.start(filter, {Place::Cursor, 0, all[i], false});
            down.start(filter, {Place::Cursor, 0, all[i], true});
            QCOMPARE(backwards(up.take()) + down.take(), all);
        }
        // and from any time
        const qint64 t = Then + 4'000'000'000;
        up.start({}, {Place::Time, t});
        down.start({}, {Place::Time, t});
        QCOMPARE(backwards(up.take()) + down.take(), cursors(folder, {}));
    }

    // Services with a new name each time are one, as in "journalctl --unit 'name@*'"
    void families()
    {
        const QHash<QString, QStringList> names{
            {u"systemd-coredump@*.service"_s, {u"systemd-coredump@21-3344-0.service"_s, u"systemd-coredump@22-3399-0.service"_s, u"systemd-coredump@3-102_104-0.service"_s}},
            {u"app-org.kde.dolphin@*.service"_s, {u"app-org.kde.dolphin@4f1c22ab9dd04e6c8e3a.service"_s, u"app-org.kde.dolphin@autostart.service"_s}},
            {u"dbus-:*-org.example.ink@*.service"_s, {u"dbus-:1.23-org.example.ink@0.service"_s, u"dbus-:1.7-org.example.ink@3.service"_s}},
        };
        const QString folder = at(u"families"_s);
        QDir().mkpath(folder);
        {
            Sample sample(folder + u"/system.journal"_s);
            for (int i = 0; i < 40; ++i)
                for (const QStringList &all : names)
                    for (const QString &name : all) {
                        const QByteArray unit = name.toUtf8(), me = QByteArray::number(getuid());
                        sample.add(Then + sample.count() * 1000, {{"MESSAGE", "of the system"}, {"_SYSTEMD_UNIT", unit}});
                        sample.add(Then + sample.count() * 1000, {{"MESSAGE", "of the person"}, {"_SYSTEMD_USER_UNIT", unit}, {"_UID", me}});
                        sample.add(Then + sample.count() * 1000, {{"MESSAGE", "Started."}, {"UNIT", unit}, {"_SYSTEMD_CGROUP", "/init.scope"}});
                    }
            sample.add(Then + sample.count() * 1000, {{"MESSAGE", "another one of systemd"}, {"UNIT", "getty@tty1.service"}, {"_SYSTEMD_CGROUP", "/init.scope"}});
        }
        for (auto it = names.cbegin(); it != names.cend(); ++it) {
            QCOMPARE(Text::family(it.value()[0]), it.key());
            for (const Filter::Where where : {Filter::System, Filter::User}) {
                const QByteArrayList wanted = cursors(folder, {where == Filter::User ? u"--user-unit"_s : u"-u"_s, it.key()});
                QCOMPARE(wanted.size(), it.value().size() * (where == Filter::User ? 40 : 80));
                Reading up(Reel::Up, folder);
                up.start({.where = where, .unit = it.key()}, {});
                QCOMPARE(up.take(), backwards(wanted));
            }
        }
        // of a family that isn't there: nothing, and not what systemd says of others
        Reading none(Reel::Up, folder);
        none.start({.where = Filter::System, .unit = u"nobody@*.service"_s}, {});
        QVERIFY(none.take().isEmpty());
        const Survey survey = Survey::make(folder);
        QCOMPARE(survey.system, (QStringList{u"app-org.kde.dolphin@*.service"_s, u"app-org.kde.dolphin@autostart.service"_s, u"dbus-:*-org.example.ink@*.service"_s, u"getty@tty1.service"_s, u"systemd-coredump@*.service"_s}));
        // the others are what they are
        for (const auto &unit : {u"user@1001.service"_s, u"getty@tty1.service"_s, u"cron@daily.service"_s, u"php8.4-fpm.service"_s, u"a-20261224.service"_s, u"backup@2026-weekly.service"_s})
            QCOMPARE(Text::family(unit), unit);
        QCOMPARE(Text::name(u"app-org.gimp\\x2d3@4f1c22ab9dd04e6c8e3a.service"_s), u"app-org.gimp-3"_s);
        QCOMPARE(Text::name(names.constBegin().key()).contains(u'*'), false);
    }

    void whatThereIs()
    {
        const QString folder = at(u"many"_s);
        const Survey survey = Survey::make(folder);
        const QJsonArray boots = QJsonDocument::fromJson(journalctl(folder, {u"--list-boots"_s, u"-o"_s, u"json"_s})).array();
        QCOMPARE(survey.boots.size(), 4);
        QCOMPARE(boots.size(), 4);
        for (qsizetype i = 0; i < 4; ++i) {
            const auto theirs = boots.at(3 - i);
            QCOMPARE(survey.boots[i].id, theirs["boot_id"_L1].toString());
            QCOMPARE(survey.boots[i].from, theirs["first_entry"_L1].toInteger());
            QCOMPARE(survey.boots[i].to, theirs["last_entry"_L1].toInteger());
        }
        for (const char *unit : {"nginx.service", "cron@daily.service", "postgresql.service"})
            QVERIFY(survey.system.contains(QLatin1String(unit)));
        QCOMPARE(survey.user, QStringList({u"dolphin.service"_s, u"photo-sync.service"_s, u"plasma-kwin_x11.service"_s}));
        QCOMPARE(survey.files.damaged + survey.files.locked, 0);
        QCOMPARE(survey.files.all, QDir(folder).entryList({u"*.journal"_s}, QDir::Files).size());
    }

    // ---- Text that wants to do something
    void harmless_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QString>("shown");
        QTest::newRow("plain") << QByteArray("a line") << u"a line"_s;
        QTest::newRow("terminal") << QByteArray("\x1b[31mred\x1b]0;title\x07") << u"␛[31mred␛]0;title␇"_s;
        QTest::newRow("eight bits") << QByteArray("\xc2\x9b" "31m") << u"<U+009B>31m"_s;
        QTest::newRow("html") << QByteArray("<b>a</b><img src=x>") << u"<b>a</b><img src=x>"_s;
        QTest::newRow("direction") << QByteArray("exe.\xe2\x80\xae" "gpj") << u"exe.<U+202E>gpj"_s;
        QTest::newRow("not utf-8") << QByteArray("caf\xe9 \xff") << u"caf\ufffd \ufffd"_s;
        QTest::newRow("nul") << QByteArray("a\0b", 3) << u"a␀b"_s;
        QTest::newRow("lines") << QByteArray("one\r\ntwo\n") << u"one␍⏎two"_s;
        QTest::newRow("invisible letters") << QByteArray("a\xf3\xa0\x81\x81") << u"a\ufffd\ufffd"_s;
        QTest::newRow("another alphabet") << QByteArray("日本 😀 été") << u"日本 😀 été"_s;
    }
    void harmless()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(QString, shown);
        QCOMPARE(Text::line(bytes, 100), shown);
        QCOMPARE(Text::line(bytes.repeated(100000), 50).size() < 500, true);
    }

    void files()
    {
        QDir().mkpath(at(u"odd"_s));
        {
            Sample sample(at(u"odd/system.journal"_s));
            const QList<QByteArray> messages{"plain", "\x1b[2J\x1b]52;c;ZXZpbA==\x07 clear", "\xc2\x9b" "2J of eight bits", "first\nsecond\n\tthird", "caf\xe9", QByteArray("nul \0 inside", 12), "<script>alert(1)</script>", "\xe2\x80\xae turned", "\xf0\x9f\x98\x80 fine", QByteArray(300000, 'x') + "\x1b[31m", "", "\\\"quoted\"\x7f"};
            for (const QByteArray &message : messages)
                sample.add(Then + sample.count(), {{"MESSAGE", message}, {"SYSLOG_IDENTIFIER", "odd\x1b[1m"}, {"_PID", "7"}, {"_HOSTNAME", "orchid"}, {"TWICE", "one"}, {"TWICE", "two\x1b"}});
        }
        const QString folder = at(u"odd"_s), text = at(u"out.txt"_s), json = at(u"out.json"_s);
        const std::atomic<bool> stop = false;
        QCOMPARE(Saver::save(folder, {}, text, Saver::Text, stop, [](qint64, qint64) {}).lines, 12);
        QCOMPARE(Saver::save(folder, {}, json, Saver::Json, stop, [](qint64, qint64) {}).lines, 12);
        for (const QString &path : {text, json}) {
            QFile file(path);
            QVERIFY(file.open(QFile::ReadOnly));
            QCOMPARE(file.permissions() & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
            const QString all = QString::fromUtf8(file.readAll());
            for (const QChar c : all)
                QVERIFY2((c >= u' ' || c == u'\n' || (c == u'\t' && path == text)) && (c < QChar(0x7f) || c >= QChar(0xa0)) && c != QChar(0x202e), qPrintable(u"%1 has U+%2"_s.arg(path).arg(uint(c.unicode()), 4, 16)));
        }
        // the JSON says the same as the one of journalctl, byte by byte
        QFile file(json);
        QVERIFY(file.open(QFile::ReadOnly));
        const QByteArrayList ours = file.readAll().trimmed().split('\n'), theirs = journalctl(folder, {u"-o"_s, u"json"_s, u"--all"_s}).trimmed().split('\n');
        QCOMPARE(ours.size(), theirs.size());
        const auto bytes = [](const QJsonValue &value) { // it writes text with control characters as numbers
            QByteArray out;
            if (value.isString())
                return value.toString().toUtf8();
            const QJsonArray list = value.toArray();
            for (const auto &one : list)
                out += one.isDouble() ? QByteArray(1, char(one.toInt())) : one.toString().toUtf8() + '|';
            return out;
        };
        for (qsizetype i = 0; i < ours.size(); ++i) {
            QJsonParseError error;
            const QJsonObject a = QJsonDocument::fromJson(ours[i], &error).object(), b = QJsonDocument::fromJson(theirs[i]).object();
            QVERIFY2(error.error == QJsonParseError::NoError, qPrintable(error.errorString()));
            for (const QString &key : a.keys())
                if (key != "TWICE"_L1)
                    QCOMPARE(bytes(a[key]), bytes(b[key]));
            QCOMPARE(a["TWICE"_L1].toArray().size(), 2);
            for (const QString &key : b.keys())
                QVERIFY2(a.contains(key) || key.startsWith("__SEQNUM"_L1), qPrintable(key));
        }
        // a message of several lines can't pretend to be another line of the log
        QFile plain(text);
        QVERIFY(plain.open(QFile::ReadOnly));
        const QByteArrayList lines = plain.readAll().split('\n');
        QVERIFY(lines[3].endsWith(": first"));
        QVERIFY(lines[4].startsWith("          ") && lines[4].endsWith("second"));
    }

    void export_is_everything()
    {
        const std::atomic<bool> stop = false;
        const Filter filter{.where = Filter::System, .unit = u"nginx.service"_s, .priority = 5, .text = u"ms for"_s};
        const Saver::Result got = Saver::save(at(u"many"_s), filter, at(u"e.txt"_s), Saver::Text, stop, [](qint64, qint64) {});
        QVERIFY(got.problem.isEmpty());
        QFile file(at(u"e.txt"_s));
        QVERIFY(file.open(QFile::ReadOnly));
        QCOMPARE(file.readAll(), journalctl(at(u"many"_s), {u"-u"_s, u"nginx.service"_s, u"-p"_s, u"5"_s, u"--grep"_s, u"ms for"_s, u"-o"_s, u"short-iso-precise"_s}));
        // given up: no file, and the one of before stays
        const std::atomic<bool> now = true;
        QVERIFY(Saver::save(at(u"many"_s), {}, at(u"e.txt"_s), Saver::Text, now, [](qint64, qint64) {}).stopped);
        QCOMPARE(QFileInfo(at(u"e.txt"_s)).size(), file.size());
        QVERIFY(!Saver::save(at(u"many"_s), {}, u"/nowhere/e.txt"_s, Saver::Text, stop, [](qint64, qint64) {}).problem.isEmpty());
    }

    // ---- Files that aren't as they should be
    void locked()
    {
        const QString folder = copy(u"locked"_s);
        QVERIFY(QFile::setPermissions(folder + u"/system.journal"_s, {}));
        const Files files = Survey::look(folder);
        QCOMPARE(files.locked, 1);
        QVERIFY(files.system);
        QCOMPARE(files.damaged, 0);
        QVERIFY(QFile::rename(folder + u"/system.journal"_s, folder + u"/user-4242.journal"_s));
        QCOMPARE(Survey::look(folder).system, false);
        QCOMPARE(Survey::look(folder).locked, 1);
        QFile::setPermissions(folder + u"/user-4242.journal"_s, QFile::ReadOwner | QFile::WriteOwner);
    }

    void damaged()
    {
        const QString folder = copy(u"damaged"_s);
        const QStringList names = QDir(folder).entryList({u"system@*.journal"_s}, QDir::Files);
        const auto lines = [&](const QString &name) { return cursors(folder + u'/' + name, {}).size(); };
        const auto cut = [&](const QString &name, qint64 size) { return QFile::resize(folder + u'/' + name, size); };
        QCOMPARE(Survey::look(folder).damaged, 0);
        const qsizetype before = lines(names[0]);
        QVERIFY(cut(names[0], QFileInfo(folder + u'/' + names[0]).size() - 4096)); // only of the room that wasn't used
        QCOMPARE(lines(names[0]), before);
        QCOMPARE(Survey::look(folder).damaged, 0);
        QVERIFY(cut(names[0], 1'000'000)); // libsystemd still opens it, with a part of the lines
        QVERIFY(lines(names[0]) > 0 && lines(names[0]) < before);
        QCOMPARE(Survey::look(folder).damaged, 1);
        QVERIFY(cut(names[1], 100'000)); // it doesn't open this one
        QCOMPARE(lines(names[1]), 0);
        QFile garbage(folder + u"/garbage.journal"_s);
        QVERIFY(garbage.open(QFile::WriteOnly));
        garbage.write(QByteArray("not a journal at all ").repeated(1000));
        garbage.close();
        QCOMPARE(Survey::look(folder).damaged, 3);
        const QByteArrayList wanted = cursors(folder, {});
        QVERIFY(wanted.size() > 1000 && wanted.size() < 60000);
        Reading down(Reel::Down, folder);
        down.start({}, {Place::Time, 1});
        QCOMPARE(down.take(), wanted);
    }

    void brokenInside() // bytes that changed anywhere: what is still there is read, and nothing hangs or crashes
    {
        const QString folder = copy(u"broken"_s);
        QRandomGenerator any(3);
        const QStringList names = QDir(folder).entryList({u"*.journal"_s}, QDir::Files);
        for (int round = 0; round < 12; ++round) {
            QFile file(folder + u'/' + names[any.bounded(int(names.size()))]);
            QVERIFY(file.open(QFile::ReadWrite));
            for (int i = 0; i < 40; ++i) {
                file.seek(any.bounded(round < 6 ? 400'000 : int(file.size())));
                file.write(QByteArray(1 + any.bounded(16), char(any.bounded(256))));
            }
            file.close();
            Reading up(Reel::Up, folder), down(Reel::Down, folder);
            down.start({}, {Place::Time, 1});
            up.start({}, {Place::Cursor, 0, down.last, true});
            QVERIFY(down.take(1000).size() <= 60000);
            QVERIFY(up.take(1000).size() <= 60000);
            Survey::make(folder);
        }
    }

    void shorterWhileItIsRead() // without the guard this ends the program with SIGBUS
    {
        const QString folder = copy(u"shorter"_s);
        Reading down(Reel::Down, folder);
        down.start({}, {Place::Time, 1});
        down.reel.more(down.run, 100);
        QCOMPARE(down.pages.constLast().lines.size(), 100);
        const QStringList names = QDir(folder).entryList({u"*.journal"_s}, QDir::Files);
        for (const QString &name : names)
            QVERIFY(QFile::resize(folder + u'/' + name, 4096));
        QVERIFY(down.take(1000).size() < 60000);
    }

    // ---- Live
    void follows()
    {
        QDir().mkpath(at(u"live"_s));
        const QString folder = at(u"live"_s);
        Reading down(Reel::Down, folder); // from an empty folder on
        down.start({.text = u"wanted"_s}, {});
        down.reel.more(down.run, 50);
        QCOMPARE(down.pages.size(), 1);
        QVERIFY(down.pages[0].end && down.pages[0].lines.isEmpty() && !down.pages[0].closed);
        QByteArrayList got;
        const auto take = [&](qsizetype until) {
            return QTest::qWaitFor([&] {
                while (!down.pages.isEmpty()) {
                    const Page page = down.pages.takeFirst();
                    for (const Line &line : page.lines)
                        got << line.message.toLatin1();
                    if (!page.lines.isEmpty())
                        down.reel.more(down.run, 50);
                }
                return got.size() >= until;
            }, 20000);
        };
        const qint64 now = Then;
        {
            Sample sample(folder + u"/system.journal"_s);
            for (int i = 0; i < 10; ++i) {
                sample.add(now + i * 1000, {{"MESSAGE", (i % 2 ? "wanted " : "other ") + QByteArray::number(i)}});
                sample.flush();
                QTest::qWait(30);
            }
            QVERIFY(take(5));
        }
        // it rotates, as journald does, and what is old goes away
        QVERIFY(QFile::rename(folder + u"/system.journal"_s, folder + u"/system@0123456789abcdef0123456789abcdef-0000000000000001-0006462aeab0acb7.journal"_s));
        {
            Sample sample(folder + u"/system.journal"_s);
            sample.countFrom(10);
            for (int i = 10; i < 20; ++i)
                sample.add(now + i * 1000, {{"MESSAGE", (i % 2 ? "wanted " : "other ") + QByteArray::number(i)}});
            sample.flush();
            QVERIFY(take(10));
            QVERIFY(QFile::remove(folder + u"/system@0123456789abcdef0123456789abcdef-0000000000000001-0006462aeab0acb7.journal"_s));
            QTest::qWait(100);
            sample.add(now + 21000, {{"MESSAGE", "wanted 21"}});
        }
        QVERIFY(take(11));
        QCOMPARE(got, QByteArrayList({"wanted 1", "wanted 3", "wanted 5", "wanted 7", "wanted 9", "wanted 11", "wanted 13", "wanted 15", "wanted 17", "wanted 19", "wanted 21"}));
    }

    void givesUp() // a search that isn't wanted any more
    {
        QThread thread;
        auto *reel = new Reel(Reel::Up, at(u"many"_s));
        reel->moveToThread(&thread);
        connect(&thread, &QThread::finished, reel, &QObject::deleteLater);
        QList<Page> pages;
        connect(reel, &Reel::read, this, [&](const Page &page) { pages << page; });
        thread.start();
        const int run = reel->next();
        for (int i = 0; i < 100; ++i) // without the stop these would be seconds
            QMetaObject::invokeMethod(reel, [=] { reel->start(run, {.text = u"no such words"_s}, {}); reel->more(run, 400); });
        QTest::qWait(20);
        reel->next();
        QElapsedTimer since;
        since.start();
        thread.quit();
        QVERIFY(thread.wait(3000));
        QVERIFY2(since.elapsed() < 200, qPrintable(QString::number(since.elapsed())));
    }
};

QTEST_GUILESS_MAIN(TestJournal)
#include "tst_journal.moc"
