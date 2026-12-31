// SPDX-License-Identifier: GPL-3.0-or-later
// The real window over a journal with invented lines: what is seen stays in its place while the list changes around it.
#include "logs.h"
#include "sample.h"

#include <QClipboard>
#include <QApplication>
#include <QJsonDocument>
#include <QJsonValue>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

static QStringList warnings;
static void hear(QtMsgType type, const QMessageLogContext &, const QString &text)
{
    if (type >= QtWarningMsg && !text.contains("portal"_L1) && !text.contains("propagateSizeHints"_L1) && !text.contains("locale"_L1) && !text.contains("platform plugin"_L1))
        warnings << text;
}

struct Open { // the window of a journal
    Logs logs;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    QQuickItem *pane = nullptr, *list = nullptr;

    explicit Open(const QString &folder)
        : logs(folder)
    {
        logs.choose({});
        engine.setInitialProperties({{u"logs"_s, QVariant::fromValue(&logs)}});
        engine.loadFromModule("WaldrichLogs", "Main");
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        if (!window)
            return;
        pane = find(window->contentItem(), "pinned");
        list = qvariant_cast<QQuickItem *>(pane->property("list"));
        (void)QTest::qWaitForWindowExposed(window);
        still();
    }
    static QQuickItem *find(QQuickItem *in, const char *property)
    {
        if (in->metaObject()->indexOfProperty(property) >= 0)
            return in;
        for (QQuickItem *child : in->childItems())
            if (QQuickItem *found = find(child, property))
                return found;
        return nullptr;
    }
    bool still()
    {
        return QTest::qWaitFor([&] { return !logs.lines()->busy(); }, 30000) && (QTest::qWait(60), !logs.lines()->busy());
    }
    // The line at the top of the view, and how much of it is above
    std::pair<QByteArray, qreal> top() const
    {
        const qreal y = list->property("contentY").toReal();
        int row = -1;
        QMetaObject::invokeMethod(list, "indexAt", qReturnArg(row), 4., y + 1);
        QQuickItem *item = nullptr;
        QMetaObject::invokeMethod(list, "itemAtIndex", qReturnArg(item), row);
        if (!item)
            qFatal("no line at the top: row %d, y %f, of %d", row, y, logs_().count());
        return item ? std::pair(logs_().cursorAt(row).toLatin1(), y - item->y()) : std::pair(QByteArray(), 0.);
    }
    const Lines &logs_() const { return *const_cast<Open *>(this)->logs.lines(); }
    int lastRow() const // the lowest on the screen
    {
        int row = -1;
        QMetaObject::invokeMethod(list, "indexAt", qReturnArg(row), 4., list->property("contentY").toReal() + list->height() - 2);
        return row;
    }
    void scroll(qreal by) { list->setProperty("contentY", list->property("contentY").toReal() + by); }
    void key(Qt::Key key, Qt::KeyboardModifiers with = {}) { QTest::keyClick(window, key, with); }
};

class TestWindow : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir, m_small;
    QHash<QByteArray, qsizetype> m_place;

private Q_SLOTS:
    void initTestCase()
    {
        Journal::guard();
        {
            Sample sample(m_dir.path() + u"/system.journal"_s);
            sample.many(20000, 1'766'500'000'000'000);
        }
        QProcess p;
        p.start(u"journalctl"_s, {u"-D"_s, m_dir.path(), u"-q"_s, u"-o"_s, u"json"_s, u"--output-fields=SAMPLE"_s});
        while (p.waitForReadyRead(30000) || p.bytesAvailable())
            while (p.canReadLine())
                m_place.insert(QJsonDocument::fromJson(p.readLine())["__CURSOR"_L1].toString().toLatin1(), m_place.size());
        QCOMPARE(m_place.size(), 20000);
        {
            Sample sample(m_small.path() + u"/system.journal"_s);
            const auto line = [&](int s, const QByteArray &text, const char *priority = "6") { sample.add(1'766'500'000'000'000 + s * 1'000'000LL, {{"PRIORITY", priority}, {"SYSLOG_IDENTIFIER", "orchid"}, {"_SYSTEMD_UNIT", "greenhouse.service"}, {"MESSAGE", text}}); };
            line(1, "first");
            line(2, "<b>bold</b> <img src=\"file:///etc/passwd\"> <a href=\"https://example.com\">link</a>", "3");
            line(3, QByteArray("\x1b[31mred\x1b]0;title\x07 \xe2\x80\xae") + "txt.exe \xff\xfe");
            line(4, QByteArray(300'000, 'x'));
            line(5, "last");
        }
        qInstallMessageHandler(hear);
    }
    void init() { warnings.clear(); }
    void cleanup() { QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(u'\n'))); }

    void opensAtTheNewest()
    {
        Open o(m_dir.path());
        QVERIFY(o.window);
        QCOMPARE(m_place.value(o.logs.lines()->cursorAt(o.lastRow()).toLatin1()), 19999);
        QVERIFY(o.pane->property("pinned").toBool());
    }
    void theSameLinesWhileOthersCome() // a long way up and down: what is on the screen moves only by what was scrolled
    {
        Open o(m_dir.path());
        o.pane->setProperty("pinned", false);
        const qreal row = o.pane->property("row").toReal(); // it grows with the letters
        const auto place = [&] { const auto [cursor, off] = o.top(); return m_place.value(cursor, -100000) * row + off; };
        qreal expected = place();
        QRandomGenerator dice(21);
        int pages = 0;
        connect(o.logs.lines(), &Lines::adding, this, [&] { ++pages; });
        for (const int way : {-1, 1, -1})
            for (int i = 0; i < 260; ++i) {
                const qreal by = way * dice.bounded(100, 1100);
                if (expected + by < 0 || (way > 0 && expected + by > 19900 * row))
                    break;
                o.scroll(by);
                expected += by;
                QTest::qWait(i % 7 ? 1 : 25);
                if (qAbs(place() - expected) > 1) // it ran faster than the reading: then it waits at the edge
                    QVERIFY2(false, qPrintable(u"step %1 of %2: %3 lines away"_s.arg(i).arg(way).arg((place() - expected) / row)));
            }
        QVERIFY2(pages > 10, qPrintable(QString::number(pages)));
        QVERIFY(o.logs.lines()->count() <= Lines::Most + Lines::Step);
    }
    void toTheEnds()
    {
        Open o(m_dir.path());
        o.key(Qt::Key_Home);
        QVERIFY(o.still());
        QCOMPARE(m_place.value(o.top().first, -1), 0);
        QVERIFY(!o.pane->property("pinned").toBool());
        o.key(Qt::Key_End);
        QVERIFY(o.still());
        QCOMPARE(m_place.value(o.logs.lines()->cursorAt(o.lastRow()).toLatin1()), 19999);
        o.logs.lines()->jump((o.logs.lines()->from() + o.logs.lines()->to()) / 2);
        QVERIFY(o.still());
        QVERIFY(qAbs(m_place.value(o.top().first) - 10000) < 400);
        o.key(Qt::Key_Down);
        for (int i = 0; i < 60; ++i)
            o.key(Qt::Key_Down);
        const QString chosen = o.pane->property("chosen").toString();
        const int row = o.logs.lines()->rowOf(chosen);
        QVERIFY(row >= 0 && row <= o.lastRow());
        QCOMPARE(o.list->property("currentIndex").toInt(), row);
    }
    void whatComesNow()
    {
        QTemporaryDir dir;
        const qint64 now = 1'766'500'000'000'000;
        Sample sample(dir.path() + u"/system.journal"_s);
        for (int i = 0; i < 200; ++i)
            sample.add(now + i * 1000, {{"MESSAGE", "old"}});
        sample.flush();
        QTRY_VERIFY(QProcess::execute(u"sh"_s, {u"-c"_s, u"test $(journalctl -q -D '%1' | wc -l) = 200"_s.arg(dir.path())}) == 0);
        Open o(dir.path());
        QCOMPARE(o.logs.lines()->count(), 200);
        const auto more = [&](int from) {
            for (int i = 0; i < 50; ++i)
                sample.add(now + (from + i) * 1000, {{"MESSAGE", "new"}});
            sample.flush();
            return QTest::qWaitFor([&] { return o.logs.lines()->count() == from + 50; }, 10000);
        };
        QVERIFY(more(200));
        QTest::qWait(50);
        QCOMPARE(o.lastRow(), 249); // it follows
        QVERIFY(o.logs.lines()->atEnd());
        o.key(Qt::Key_Up);
        o.key(Qt::Key_Up);
        o.scroll(-700);
        const auto before = o.top();
        QVERIFY(more(250));
        QTest::qWait(50);
        QCOMPARE(o.top(), before); // and stays, when somebody looks at something
    }
    void nothingIsInterpreted()
    {
        Open o(m_small.path());
        QCOMPARE(o.logs.lines()->count(), 5);
        QMetaObject::invokeMethod(o.pane, "choose", QVariant(1));
        o.key(Qt::Key_Return);
        QTest::qWait(700);
        int seen = 0;
        const std::function<void(QQuickItem *)> walk = [&](QQuickItem *item) {
            const QString text = item->property("text").toString();
            if (text.contains("<b>"_L1)) {
                ++seen;
                QCOMPARE(item->property("textFormat").toInt(), int(Qt::PlainText));
            }
            for (const QChar c : text)
                QVERIFY(c == u'\n' || c == u'\t' || (c.isPrint() && c.unicode() != 0x202e));
            for (QQuickItem *child : item->childItems())
                walk(child);
        };
        walk(o.window->contentItem());
        QCOMPARE(seen, 2); // the row and the details
        QMetaObject::invokeMethod(o.pane, "choose", QVariant(3)); // the long one
        QTest::qWait(300);
        walk(o.window->contentItem());
        o.key(Qt::Key_C, Qt::ControlModifier);
        QTRY_VERIFY(QApplication::clipboard()->text().contains("orchid: xxxx"_L1));
    }
    void aServiceAndASearch()
    {
        Open o(m_dir.path());
        o.window->setProperty("span_", u"today"_s);
        QMetaObject::invokeMethod(o.window, "go", QVariant(u"system"_s), QVariant(u"nginx.service"_s), QVariant(true));
        QVERIFY(o.still());
        QCOMPARE(o.logs.filter()[u"unit"_s].toString(), u"nginx.service"_s);
        QVERIFY(o.logs.lines()->count() > 0);
        QVERIFY(o.window->title().contains("nginx"_L1));
        for (const QChar c : u"nothinghasthis"_s)
            QTest::keyClick(o.window, c.toLatin1()); // typing is searching
        QTRY_COMPARE(o.logs.filter()[u"text"_s].toString(), u"nothinghasthis"_s);
        QVERIFY(o.still());
        QCOMPARE(o.logs.lines()->count(), 0);
        o.key(Qt::Key_Escape);
        QTRY_VERIFY(o.logs.filter()[u"text"_s].toString().isEmpty());
        QVERIFY(o.still());
        QVERIFY(o.logs.lines()->count() > 0);
    }
};

QTEST_MAIN(TestWindow)
#include "tst_window.moc"
