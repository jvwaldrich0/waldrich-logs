// SPDX-License-Identifier: GPL-3.0-or-later
#include "lines.h"

#include <QDateTime>

using namespace Qt::StringLiterals;

Lines::Lines(const QString &folder, QObject *parent)
    : QAbstractListModel(parent)
{
    qRegisterMetaType<Page>();
    m_up.reel = new Reel(Reel::Up, folder);
    m_down.reel = new Reel(Reel::Down, folder);
    for (Side *side : {&m_up, &m_down}) {
        side->reel->moveToThread(&side->thread);
        connect(&side->thread, &QThread::finished, side->reel, &QObject::deleteLater);
        side->thread.start();
    }
    connect(m_down.reel, &Reel::started, this, &Lines::begun);
    connect(m_down.reel, &Reel::read, this, &Lines::fromDown);
    connect(m_up.reel, &Reel::read, this, &Lines::fromUp);
}

Lines::~Lines()
{
    for (Side *side : {&m_up, &m_down}) {
        side->reel->next(); // it gives up what it is reading
        side->thread.quit();
        side->thread.wait();
    }
}

// ---- What is asked for

void Lines::place(Side &side, const Place &place)
{
    side.run = side.reel->next();
    side.asked = side.end = side.closed = false;
    QMetaObject::invokeMethod(side.reel, &Reel::start, side.run, m_filter, place);
}

void Lines::ask(Side &side, int lines)
{
    side.asked = true;
    QMetaObject::invokeMethod(side.reel, &Reel::more, side.run, lines);
}

void Lines::show(const Filter &filter)
{
    m_filter = filter;
    newest();
}

void Lines::newest()
{
    begin(m_filter.until ? Place{Place::Time, m_filter.until + 1, {}, false} : Place{});
}

void Lines::oldest()
{
    begin({Place::Time, qMax(m_filter.since, 1), {}, false});
}

void Lines::jump(double ms)
{
    begin({Place::Time, qMax(qint64(ms * 1000), qMax(m_filter.since, 1)), {}, false});
}

void Lines::begin(const Place &where)
{
    m_place = where;
    m_waiting = true;
    m_stopped = false;
    m_problem = 0;
    m_reached = 0;
    m_up.run = m_up.reel->next();
    m_up.asked = false;
    place(m_down, where);
    Q_EMIT stateChanged();
}

void Lines::begun(int run, const QByteArray &last, qint64 from, qint64 to)
{
    if (run != m_down.run)
        return;
    m_from = from;
    m_to = to;
    place(m_up, m_place.kind == Place::End ? Place{Place::Cursor, 0, last, true} : m_place);
    // One side after the other: the first rows say where the list begins
    ask(m_place.kind == Place::End || (m_filter.until && m_place.at > m_filter.until) ? m_up : m_down);
    Q_EMIT stateChanged();
}

void Lines::look(int first, int last)
{
    m_first = qBound(0, first, qMax(0, count() - 1));
    m_last = qBound(m_first, last, qMax(0, count() - 1));
    if (m_waiting || m_stopped || m_problem)
        return;
    const bool before = busy();
    if (!m_up.asked && !m_up.end && m_first < Near)
        ask(m_up);
    // after the last line it goes on waiting for new ones, as long as there is room
    if (!m_down.asked && !m_down.closed && (m_last > count() - 1 - Near || (m_down.end && count() < Most)))
        ask(m_down);
    if (busy() != before)
        Q_EMIT stateChanged();
}

void Lines::stop()
{
    if (!busy())
        return;
    m_stopped = true;
    m_up.reel->stop();
    m_down.reel->stop();
    Q_EMIT stateChanged();
}

void Lines::go()
{
    m_stopped = false;
    look(m_first, m_last);
    Q_EMIT stateChanged();
}

void Lines::sleep(bool on)
{
    QMetaObject::invokeMethod(m_down.reel, &Reel::sleep, on);
}

// ---- What comes

void Lines::clear()
{
    if (!m_lines.empty()) {
        beginResetModel();
        m_lines.clear();
        endResetModel();
    }
    m_first = m_last = 0;
}

void Lines::fromUp(const Page &page)
{
    if (page.run != m_up.run)
        return;
    const bool fresh = m_waiting;
    if (fresh) {
        clear();
        m_waiting = false;
    }
    const bool empty = m_lines.empty();
    if (const int n = int(page.lines.size())) {
        Q_EMIT adding(n);
        beginInsertRows({}, 0, n - 1);
        for (const Line &line : page.lines)
            m_lines.push_front(line);
        m_first += empty ? 0 : n;
        m_last += empty ? 0 : n;
        endInsertRows();
        Q_EMIT added();
        if (!empty) // the day may have been written there
            Q_EMIT dataChanged(index(n), index(n), {NewDay});
    }
    if (page.reached)
        m_reached = page.reached;
    if (!page.part) {
        m_up.asked = false;
        m_up.end = page.end;
        m_problem = page.problem;
        if (page.end && !m_lines.empty())
            Q_EMIT dataChanged(index(0), index(0), {NewDay});
    }
    if (!page.lines.isEmpty())
        Q_EMIT countChanged();
    Q_EMIT stateChanged();
    if (fresh || (empty && !page.lines.isEmpty())) {
        m_first = m_last = qMax(0, count() - 1); // until the list says it
        Q_EMIT filled(-1);
    }
    trimBottom();
    look(m_first, m_last);
}

void Lines::fromDown(const Page &page)
{
    if (page.run != m_down.run)
        return;
    const bool fresh = m_waiting && (m_place.kind != Place::End || page.problem);
    if (fresh) {
        clear();
        m_waiting = false;
    }
    if (const int n = int(page.lines.size())) {
        beginInsertRows({}, count(), count() + n - 1);
        m_lines.insert(m_lines.end(), page.lines.cbegin(), page.lines.cend());
        endInsertRows();
        m_to = qMax(m_to, page.lines.constLast().at);
    }
    if (page.reached)
        m_reached = page.reached;
    if (!page.part) {
        // an empty page at the end isn't the answer yet: the reader waits
        m_down.asked = page.end && page.lines.isEmpty() && !page.closed;
        m_down.end = page.end;
        m_down.closed = page.closed;
        m_problem = page.problem;
    }
    if (!page.lines.isEmpty())
        Q_EMIT countChanged();
    if (fresh)
        Q_EMIT filled(0);
    else if (!page.lines.isEmpty())
        Q_EMIT added();
    trimTop();
    look(m_first, m_last); // and waits for more, which is what being at the end means
    Q_EMIT stateChanged();
}

void Lines::trimTop()
{
    const int n = qMin(count() - Most, m_first - Near);
    if (n <= 0)
        return;
    Q_EMIT adding(-n);
    beginRemoveRows({}, 0, n - 1);
    m_lines.erase(m_lines.begin(), m_lines.begin() + n);
    m_first -= n;
    m_last -= n;
    endRemoveRows();
    place(m_up, {Place::Cursor, 0, m_lines.front().cursor, false});
    Q_EMIT added();
    Q_EMIT countChanged();
    Q_EMIT stateChanged();
}

void Lines::trimBottom()
{
    const int n = qMin(count() - Most, count() - 1 - m_last - Near);
    if (n <= 0)
        return;
    beginRemoveRows({}, count() - n, count() - 1);
    m_lines.erase(m_lines.end() - n, m_lines.end());
    endRemoveRows();
    place(m_down, {Place::Cursor, 0, m_lines.back().cursor, false});
    Q_EMIT countChanged();
    Q_EMIT stateChanged();
}

// ---- What the list shows

QVariant Lines::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= count())
        return {};
    const Line &line = m_lines[size_t(index.row())];
    const auto when = [](const Line &one) { return QDateTime::fromMSecsSinceEpoch(one.at / 1000); };
    switch (role) {
    case Message:
        return line.message;
    case Source:
        return line.source;
    case Priority:
        return line.priority;
    case Clock:
        return when(line).time().toString(u"HH:mm:ss"_s);
    case Day:
        return when(line).date().toString(Qt::ISODate);
    case NewDay:
        return index.row() ? when(line).date() != when(m_lines[size_t(index.row() - 1)]).date() : m_up.end;
    }
    return {};
}

QHash<int, QByteArray> Lines::roleNames() const
{
    return {{Message, "message"}, {Source, "source"}, {Priority, "priority"}, {Clock, "clock"}, {Day, "day"}, {NewDay, "newDay"}};
}

double Lines::timeAt(int row) const
{
    return row >= 0 && row < count() ? double(m_lines[size_t(row)].at / 1000) : 0;
}

QString Lines::cursorAt(int row) const
{
    return row >= 0 && row < count() ? QString::fromLatin1(m_lines[size_t(row)].cursor) : QString();
}

int Lines::rowOf(const QString &cursor) const
{
    const QByteArray wanted = cursor.toLatin1();
    const auto it = std::find_if(m_lines.cbegin(), m_lines.cend(), [&](const Line &one) { return one.cursor == wanted; });
    return it == m_lines.cend() ? -1 : int(it - m_lines.cbegin());
}
