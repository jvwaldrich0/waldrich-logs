// SPDX-License-Identifier: GPL-3.0-or-later
#include "notices.h"
#include "text.h"

using namespace Qt::StringLiterals;

Notices::Notices(Clock clock, QObject *parent)
    : QObject(parent)
    , m_clock(std::move(clock))
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &Notices::check);
}

Notices::Row *Notices::find(bool user, const QString &unit)
{
    for (Row &row : m_rows)
        if (row.failure.user == user && Text::family(row.failure.unit) == Text::family(unit))
            return &row;
    return nullptr;
}

void Notices::already(const Failure &failure)
{
    if (find(failure.user, failure.unit))
        return;
    m_rows.append({failure, 0, 1, true, true, false});
    Q_EMIT changed();
}

void Notices::failed(const Failure &failure)
{
    const qint64 now = m_clock();
    Row next{failure, now};
    if (const Row *row = find(failure.user, failure.unit)) {
        next.times = row->old ? 1 : row->times + 1;
        m_rows.removeAt(row - m_rows.constData());
    }
    m_rows.prepend(next);
    if (m_rows.size() > Most)
        m_rows.removeLast();

    const QString key = (failure.user ? u"u/"_s : u"s/"_s) + Text::family(failure.unit);
    const auto before = m_last.constFind(key);
    const bool quiet = before == m_last.cend() || now - *before >= Quiet || now < *before; // or the clock was set back
    m_last.insert(key, now);
    m_last.removeIf([&](const auto &it) { return now - it.value() >= Quiet; });
    if (quiet) {
        m_new << failure;
        if (!m_timer.isActive())
            m_timer.start(int(qBound(Together, m_told + Apart - now, Apart)));
    }
    Q_EMIT changed();
}

void Notices::check()
{
    if (m_new.isEmpty())
        return;
    m_told = m_clock();
    m_timer.stop();
    Q_EMIT tell(std::exchange(m_new, {}));
}

void Notices::running(bool user, const QString &unit)
{
    if (Row *row = find(user, unit); row && row->failure.unit == unit && !row->running) {
        row->running = true;
        Q_EMIT changed();
    }
}

void Notices::saw(bool user, const QString &unit)
{
    bool any = false;
    for (Row &row : m_rows)
        if (!row.seen && (unit.isEmpty() || (row.failure.user == user && row.failure.unit == unit)))
            any = row.seen = true;
    if (any)
        Q_EMIT changed();
}

void Notices::forget()
{
    m_rows.clear();
    Q_EMIT changed();
}
