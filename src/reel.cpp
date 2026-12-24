// SPDX-License-Identifier: GPL-3.0-or-later
#include "reel.h"

#include <QElapsedTimer>

Reel::Reel(Way way, const QString &folder)
    : m_way(way)
    , m_folder(folder)
{
}

bool Reel::open()
{
    if (m_journal && m_journal->get())
        return true;
    m_journal = std::make_unique<Journal>(m_folder);
    if (!m_journal->get())
        return false;
    if (m_way == Down) { // it is told of changes from here on, so nothing falls between the reading and the waiting
        const int fd = sd_journal_get_fd(m_journal->get());
        if (fd >= 0) {
            m_news = std::make_unique<QSocketNotifier>(fd, QSocketNotifier::Read);
            m_news->setEnabled(!m_asleep);
            connect(m_news.get(), &QSocketNotifier::activated, this, &Reel::changed);
        }
    }
    return true;
}

bool Reel::place(const Place &place)
{
    sd_journal *j = m_journal->get();
    m_skip.clear();
    m_before = 0;
    switch (place.kind) {
    case Place::End:
        return sd_journal_seek_tail(j) >= 0;
    case Place::Time:
        m_before = m_way == Up ? place.at : 0;
        return sd_journal_seek_realtime_usec(j, uint64_t(qMax(place.at, 1))) >= 0;
    case Place::Cursor:
        if (place.cursor.isEmpty()) // of a journal that was empty
            return sd_journal_seek_head(j) >= 0;
        if (!place.with)
            m_skip = place.cursor;
        return sd_journal_seek_cursor(j, place.cursor.constData()) >= 0;
    }
    return false;
}

void Reel::start(int run, const Filter &filter, const Place &where)
{
    if (run != m_run)
        return;
    m_mine = run;
    m_filter = filter;
    m_wanted = 0;
    m_end = false;
    m_first = true;
    m_needle = std::make_unique<Needle>(filter.text);
    if (!open()) {
        Page out;
        out.run = run;
        out.problem = m_journal->problem();
        out.end = out.closed = true;
        Q_EMIT read(out);
        return;
    }
    sd_journal *j = m_journal->get();
    QByteArray last;
    if (m_way == Down && where.kind != Place::Cursor) { // from this line on it is "new", for both directions
        sd_journal_flush_matches(j);
        if (sd_journal_seek_tail(j) >= 0 && sd_journal_previous(j) > 0)
            last = m_journal->cursor();
    }
    m_journal->apply(filter);
    if (m_way == Down && where.kind != Place::Cursor) {
        qint64 from = 0, to = 0;
        if (filter.since ? sd_journal_seek_realtime_usec(j, uint64_t(filter.since)) >= 0 : sd_journal_seek_head(j) >= 0)
            if (sd_journal_next(j) > 0)
                from = m_journal->at();
        if (filter.until ? sd_journal_seek_realtime_usec(j, uint64_t(filter.until)) >= 0 : sd_journal_seek_tail(j) >= 0)
            if (sd_journal_previous(j) > 0)
                to = m_journal->at();
        Q_EMIT started(run, last, from, qMax(from, to));
    }
    Place begin = where;
    if (m_way == Down && where.kind == Place::End)
        begin = {Place::Cursor, 0, last, false};
    place(begin);
}

void Reel::more(int run, int lines)
{
    if (run != m_run || run != m_mine || !m_journal->get())
        return;
    m_stop = false;
    m_wanted = lines;
    look();
}

void Reel::look()
{
    if (!m_wanted || m_mine != m_run)
        return;
    sd_journal *j = m_journal->get();
    Page page;
    page.run = m_mine;
    QElapsedTimer since;
    since.start();
    int steps = 0;
    while (page.lines.size() < m_wanted) {
        // often enough to be quick to give up, and seldom enough to cost nothing
        if (++steps % 64 == 0) {
            if (m_mine != m_run)
                return;
            if (m_stop) {
                page.stopped = true;
                break;
            }
            if (since.elapsed() > 80) { // what was found until now
                page.part = true;
                m_wanted -= int(page.lines.size());
                Q_EMIT read(page);
                page.lines.clear();
                page.part = false;
                since.restart();
            }
        }
        const int step = m_way == Up ? sd_journal_previous(j) : sd_journal_next(j);
        if (step <= 0) {
            page.end = true;
            page.problem = step < 0 ? -step : 0;
            page.closed = step < 0;
            break;
        }
        if (m_first) {
            m_first = false;
            if (!m_skip.isEmpty() && sd_journal_test_cursor(j, m_skip.constData()) > 0)
                continue;
        }
        const qint64 at = m_journal->at();
        if (m_before && at >= m_before)
            continue;
        if ((m_way == Up && m_filter.since && at < m_filter.since) || (m_way == Down && m_filter.until && at > m_filter.until)) {
            page.end = page.closed = true;
            break;
        }
        page.reached = at;
        if (!m_filter.text.isEmpty() && !m_needle->in(m_journal->data("MESSAGE")))
            continue;
        page.lines.append(m_journal->line());
    }
    const bool told = m_end; // that this is the end
    m_end = page.end;
    if (m_way == Down && page.end && !page.closed) {
        if (page.lines.isEmpty() && told)
            return; // still nothing new, and it is still waited for
        if (page.lines.isEmpty()) {
            Q_EMIT read(page);
            return;
        }
    }
    m_wanted = 0;
    Q_EMIT read(page);
}

void Reel::changed()
{
    if (!m_journal || !m_journal->get())
        return;
    sd_journal_process(m_journal->get()); // new lines, or files that came and went
    if (m_end)
        look();
}

void Reel::sleep(bool on)
{
    m_asleep = on;
    if (!m_news)
        return;
    m_news->setEnabled(!on);
    if (!on)
        changed();
}
