// SPDX-License-Identifier: GPL-3.0-or-later
// The list: a small part of a big journal, that moves with what is seen. MANY=1000000 does it with a million lines.
#include "lines.h"
#include "sample.h"

#include <QAbstractItemModelTester>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonValue>
#include <QProcess>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

static qint64 memory() // of this process alone, in MB
{
    QFile file(u"/proc/self/status"_s);
    if (!file.open(QFile::ReadOnly))
        return 0;
    const QByteArray all = file.readAll();
    const qsizetype at = all.indexOf("RssAnon:");
    return all.mid(at + 8, 20).simplified().split(' ').value(0).toLongLong() / 1024;
}

class TestLines : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_folder;
    QByteArrayList m_all; // the cursors, by journalctl
    QHash<QByteArray, qsizetype> m_place;

    QByteArrayList list(const QStringList &arguments) const
    {
        QProcess p;
        p.start(u"journalctl"_s, QStringList{u"-D"_s, m_folder, u"-q"_s, u"-o"_s, u"json"_s, u"--output-fields=SAMPLE"_s} + arguments);
        QByteArrayList out;
        while (p.waitForReadyRead(60000) || p.bytesAvailable())
            while (p.canReadLine())
                out << QJsonDocument::fromJson(p.readLine())["__CURSOR"_L1].toString().toLatin1();
        return out;
    }
    static bool settled(const Lines &lines) { return QTest::qWaitFor([&] { return !lines.busy(); }, 60000); }
    // Every row follows the one before it in the journal: none is missing, none is twice
    bool whole(const Lines &lines) const
    {
        const auto &rows = lines.all();
        for (size_t i = 0; i < rows.size(); ++i)
            if (m_place.value(rows[i].cursor, -1) != m_place.value(rows[0].cursor, -1) + qsizetype(i))
                return false;
        return rows.empty() || m_place.contains(rows[0].cursor);
    }

private Q_SLOTS:
    void initTestCase()
    {
        Journal::guard();
        m_folder = m_dir.path();
        const int many = qMax(30000, qEnvironmentVariableIntValue("MANY"));
        {
            Sample sample(m_folder + u"/system.journal"_s);
            sample.many(many, 1'766'500'000'000'000);
        }
        m_all = list({});
        QCOMPARE(m_all.size(), many);
        for (qsizetype i = 0; i < m_all.size(); ++i)
            m_place.insert(m_all[i], i);
    }

    void beginsAtTheEnd()
    {
        Lines lines(m_folder);
        QAbstractItemModelTester tester(&lines);
        QSignalSpy filled(&lines, &Lines::filled);
        QElapsedTimer since;
        since.start();
        lines.show({});
        QVERIFY(QTest::qWaitFor([&] { return lines.count() > 0; }));
        qInfo("the first lines after %lld ms", since.elapsed());
        QVERIFY(settled(lines));
        QCOMPARE(filled.size(), 1);
        QCOMPARE(filled[0][0].toInt(), -1);
        QVERIFY(lines.atEnd() && !lines.atStart());
        QVERIFY(lines.count() <= 2 * Lines::Step);
        QCOMPARE(lines.all().back().cursor, m_all.constLast());
        QVERIFY(whole(lines));
        QCOMPARE(lines.timeAt(lines.count() - 1), lines.to());
        QVERIFY(lines.from() > 0 && lines.from() < lines.timeAt(0));
    }

    void scrollsAnywhere() // as a person does, in pages, by the bar and back
    {
        Lines lines(m_folder);
        QAbstractItemModelTester tester(&lines);
        lines.show({});
        QVERIFY(settled(lines));
        QRandomGenerator any(5);
        int first = lines.count() - 40;
        // what is seen stays where it is while rows come and go before it
        connect(&lines, &Lines::adding, this, [&](int before) { first += lines.count() ? before : 0; });
        connect(&lines, &Lines::filled, this, [&](int row) { first = row < 0 ? qMax(0, lines.count() - 40) : row; });
        const qint64 before = memory();
        int most = 0;
        for (int i = 0; i < 1500; ++i) {
            const int act = any.bounded(100);
            if (act == 0)
                lines.jump(lines.from() + any.generateDouble() * (lines.to() - lines.from()));
            else if (act == 1)
                lines.newest();
            else if (act == 2)
                lines.oldest();
            else
                first += (i / 200) % 2 ? any.bounded(-60, 300) : any.bounded(-300, 60);
            first = qBound(0, first, qMax(0, lines.count() - 40));
            const QByteArray seen = lines.count() ? lines.all()[size_t(first)].cursor : QByteArray();
            lines.look(first, first + 39);
            if (i % 3 == 0 || act < 3)
                QVERIFY(settled(lines));
            if (act > 2 && !seen.isEmpty())
                QCOMPARE(lines.all()[size_t(first)].cursor, seen);
            most = qMax(most, lines.count());
            QVERIFY2(whole(lines), qPrintable(QString::number(i)));
        }
        QVERIFY2(most <= Lines::Most + Lines::Step, qPrintable(QString::number(most)));
        const qint64 more = memory() - before;
        QVERIFY2(more < 40, qPrintable(u"%1 MB more"_s.arg(more)));
        qInfo("at most %d rows, %lld MB more after scrolling", most, more);
    }

    void fromOneEndToTheOther()
    {
        Lines lines(m_folder);
        lines.oldest();
        QVERIFY(settled(lines));
        QVERIFY(lines.atStart());
        QCOMPARE(lines.all().front().cursor, m_all.constFirst());
        QSet<QByteArray> seen;
        int first = 0;
        connect(&lines, &Lines::adding, this, [&](int before) { first += before; });
        for (int i = 0; i < 20000 && seen.size() < 25000; ++i) {
            for (int k = first; k < qMin(first + 200, lines.count()); ++k)
                seen.insert(lines.all()[size_t(k)].cursor);
            first = qMin(first + 200, lines.count() - 1);
            lines.look(first, first + 40);
            QVERIFY(settled(lines));
        }
        QVERIFY(seen.size() >= 25000);
        for (qsizetype i = 0; i < 25000; ++i)
            QVERIFY(seen.contains(m_all[i]));
    }

    void jumps()
    {
        Lines lines(m_folder);
        lines.show({});
        QVERIFY(settled(lines));
        for (double part : {0.0, 0.3, 0.71, 1.0}) {
            QSignalSpy filled(&lines, &Lines::filled);
            const double to = lines.from() + part * (lines.to() - lines.from());
            QElapsedTimer since;
            since.start();
            lines.jump(to);
            QVERIFY(QTest::qWaitFor([&] { return !filled.isEmpty(); }));
            QVERIFY2(since.elapsed() < 500, qPrintable(QString::number(since.elapsed())));
            QVERIFY(lines.timeAt(0) >= to);
            QVERIFY(settled(lines));
            QVERIFY(whole(lines));
        }
        lines.jump(lines.to() + 1e9); // after everything: the last ones
        QVERIFY(settled(lines));
        QVERIFY(lines.count() > 0 && lines.atEnd());
        QCOMPARE(lines.all().back().cursor, m_all.constLast());
    }

    void searches()
    {
        const QByteArrayList wanted = list({u"--grep"_s, u"took 5 ms"_s});
        QVERIFY(wanted.size() > 10);
        Lines lines(m_folder);
        lines.show({.text = u"took 5 ms"_s});
        QElapsedTimer since;
        since.start();
        for (int i = 0; i < 1000 && lines.count() < wanted.size() && !lines.atStart(); ++i) {
            QVERIFY(settled(lines));
            lines.look(0, 30);
        }
        qInfo("searched everything in %lld ms", since.elapsed());
        QVERIFY(settled(lines));
        const qsizetype n = qMin(wanted.size(), qsizetype(lines.count()));
        QVERIFY(n == wanted.size() || lines.count() >= Lines::Most);
        for (qsizetype i = 0; i < n; ++i)
            QCOMPARE(lines.all()[size_t(i)].cursor, wanted[i]);
        // nothing found: it says so, at both ends
        lines.show({.text = u"no such words"_s});
        QVERIFY(settled(lines));
        QVERIFY(!lines.count() && lines.atStart() && lines.atEnd());
    }

    void stops()
    {
        Lines lines(m_folder);
        lines.show({.text = u"no such words"_s});
        lines.stop();
        QVERIFY(settled(lines));
        QVERIFY(lines.stopped());
        const bool early = !lines.atStart();
        lines.look(0, 0);
        QVERIFY(!lines.busy()); // it doesn't go on by itself
        lines.go();
        QVERIFY(settled(lines));
        QVERIFY(lines.atStart() && !lines.stopped());
        if (!early)
            qInfo("the search was over before the stop");
        // another choice in the middle of a search: only the last one counts
        for (int i = 0; i < 30; ++i)
            lines.show({.text = u"no such words %1"_s.arg(i)});
        lines.show({.where = Filter::Kernel});
        QVERIFY(settled(lines));
        QVERIFY(lines.count() > 0);
        for (const Line &line : lines.all())
            QCOMPARE(line.source, u"kernel"_s);
    }

    void follows() // while it is written, also when somebody scrolls up in the meantime
    {
        const QString folder = m_folder + u"/live"_s;
        QDir().mkpath(folder);
        Sample sample(folder + u"/system.journal"_s);
        const qint64 then = 1'766'500'000'000'000;
        const auto write = [&](int n) {
            for (int i = 0; i < n; ++i)
                sample.add(then + sample.count(), {{"MESSAGE", QByteArray::number(sample.count())}, {"PRIORITY", "6"}});
            sample.flush();
        };
        const auto rising = [](const Lines &lines) {
            for (size_t i = 1; i < lines.all().size(); ++i)
                if (lines.all()[i].message.toInt() != lines.all()[i - 1].message.toInt() + 1)
                    return false;
            return true;
        };
        write(1000);
        QTest::qWait(500);
        Lines lines(folder);
        lines.show({});
        QVERIFY(settled(lines));
        const auto last = [&] { return lines.count() ? lines.all().back().message.toInt() : -1; };
        QCOMPARE(last(), 999);
        for (int i = 0; i < 40; ++i) { // the list stays at its end
            write(300);
            QVERIFY(QTest::qWaitFor([&] {
                lines.look(lines.count() - 40, lines.count() - 1);
                return last() == sample.count() - 1;
            }, 10000));
            QVERIFY(lines.count() <= Lines::Most + Lines::Step);
            QVERIFY(rising(lines));
        }
        // scrolled up: it takes no more than there is room for, and what is seen doesn't go away
        const QString seen = lines.cursorAt(lines.count() / 2);
        lines.look(lines.rowOf(seen), lines.rowOf(seen) + 40);
        write(9000);
        QTest::qWait(1500);
        QVERIFY(lines.count() <= Lines::Most + Lines::Step);
        QVERIFY(lines.rowOf(seen) >= 0);
        QVERIFY(!lines.atEnd());
        QVERIFY(rising(lines));
        for (int i = 0; i < 200 && last() < sample.count() - 1; ++i) {
            lines.look(lines.count() - 40, lines.count() - 1);
            QTest::qWait(10);
        }
        QCOMPARE(last(), sample.count() - 1);
        QVERIFY(rising(lines));
        // nobody looks: it waits, and catches up afterwards
        lines.sleep(true);
        write(5);
        QTest::qWait(600);
        const int asleep = last();
        lines.sleep(false);
        QTRY_COMPARE_WITH_TIMEOUT(last(), sample.count() - 1, 5000);
        QCOMPARE(asleep, sample.count() - 6);
    }

    void nothing()
    {
        QTemporaryDir empty;
        Lines lines(empty.path());
        lines.show({});
        QVERIFY(settled(lines));
        QVERIFY(lines.count() == 0 && lines.atStart() && lines.atEnd() && !lines.problem());
        Lines none(u"/nowhere/at/all"_s);
        none.show({});
        QVERIFY(settled(none));
        QCOMPARE(none.problem(), ENOENT);
    }
};

QTEST_MAIN(TestLines)
#include "tst_lines.moc"
