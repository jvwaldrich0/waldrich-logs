// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "journal.h"

#include <QObject>
#include <QSocketNotifier>
#include <atomic>
#include <memory>

// Where to begin.
struct Place {
    enum Kind { End, Time, Cursor };
    Kind kind = End;
    qint64 at = 0; // the lines before it go up, the others down
    QByteArray cursor;
    bool with = false; // also the line of the cursor itself
};

struct Page {
    int run = 0;
    QList<Line> lines; // in the order in which they were read
    bool end = false; // there is no more in this direction. Down, more can still come
    bool closed = false; // and nothing will come: it is the end of the period, or it can't be read
    bool stopped = false;
    bool part = false; // of what was asked for: the reading goes on
    qint64 reached = 0; // the time of the last line that was looked at
    int problem = 0; // errno
};

// Reads the journal in one direction, in a thread of its own. It reads only as many lines as are asked for, and going down it
// waits for new ones after the last.
class Reel : public QObject
{
    Q_OBJECT

public:
    enum Way { Up, Down };
    Reel(Way way, const QString &folder);

    // From any thread: what is being read is of no use any more
    int next() { return ++m_run; }
    void stop() { m_stop = true; }

public Q_SLOTS:
    void start(int run, const Filter &filter, const Place &place); // and nothing is read until more()
    void more(int run, int lines);
    void sleep(bool on); // nobody is looking: new lines wait

Q_SIGNALS:
    void started(int run, const QByteArray &last, qint64 from, qint64 to); // the newest line of the journal, and the time of the first and the last that fit the filter
    void read(const Page &page);

private:
    bool open();
    void look();
    void changed();
    bool place(const Place &place);

    const Way m_way;
    const QString m_folder;
    std::atomic<int> m_run = 0;
    std::atomic<bool> m_stop = false;
    std::unique_ptr<Journal> m_journal;
    std::unique_ptr<QSocketNotifier> m_news;
    std::unique_ptr<Needle> m_needle;
    Filter m_filter;
    QByteArray m_skip; // the line that is already known, at the beginning
    qint64 m_before = 0;
    int m_mine = 0, m_wanted = 0;
    bool m_end = false, m_asleep = false, m_first = false;
};

Q_DECLARE_METATYPE(Page)
