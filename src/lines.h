// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "reel.h"

#include <QAbstractListModel>
#include <QThread>
#include <QtQmlIntegration/qqmlintegration.h>
#include <deque>

// The rows of the list: only a part of the journal around what is seen. The list says which rows it shows, and what is missing
// is read, before the first or after the last one, while the other side is let go.
class Lines : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged) // reading, and there is something to wait for
    Q_PROPERTY(bool atStart READ atStart NOTIFY stateChanged) // the first line of all is here
    Q_PROPERTY(bool atEnd READ atEnd NOTIFY stateChanged) // the last one
    Q_PROPERTY(bool stopped READ stopped NOTIFY stateChanged) // by the person, before the end
    Q_PROPERTY(double reached READ reached NOTIFY stateChanged) // how far a search got, milliseconds since 1970
    Q_PROPERTY(double from READ from NOTIFY stateChanged) // the time of the first line of all, and of the last
    Q_PROPERTY(double to READ to NOTIFY stateChanged)
    Q_PROPERTY(int problem READ problem NOTIFY stateChanged)

public:
    enum Role { Message = Qt::UserRole, Source, Priority, Clock, Day, NewDay };
    static constexpr int Most = 4000, Step = 400, Near = 300;

    explicit Lines(const QString &folder = {}, QObject *parent = nullptr);
    ~Lines() override;

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_lines.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_lines.size()); }
    bool busy() const { return m_waiting || m_up.asked || (m_down.asked && !m_down.end); }
    bool atStart() const { return m_up.end; }
    bool atEnd() const { return m_down.end && (m_down.asked || m_down.closed); }
    bool stopped() const { return m_stopped; }
    double reached() const { return m_reached / 1000; }
    double from() const { return m_from / 1000; }
    double to() const { return m_to / 1000; }
    int problem() const { return m_problem; }
    const Filter &filter() const { return m_filter; }
    const std::deque<Line> &all() const { return m_lines; }

    void show(const Filter &filter); // from the newest line on
    Q_INVOKABLE void newest();
    Q_INVOKABLE void oldest();
    Q_INVOKABLE void jump(double ms);
    Q_INVOKABLE void look(int first, int last); // these rows are on the screen
    Q_INVOKABLE void stop();
    Q_INVOKABLE void go(); // on, after a stop
    Q_INVOKABLE double timeAt(int row) const;
    Q_INVOKABLE QString cursorAt(int row) const;
    Q_INVOKABLE int rowOf(const QString &cursor) const;
    void sleep(bool on);

Q_SIGNALS:
    void countChanged();
    void stateChanged();
    void filled(int row); // the list is another one: this row goes to the top, or the last one to the bottom with -1
    void adding(int before); // rows come before the first one; the list keeps what is seen in its place
    void added();

private:
    struct Side {
        Reel *reel = nullptr;
        QThread thread;
        int run = 0;
        bool asked = false, end = false, closed = false;
    };
    void begin(const Place &place);
    void begun(int run, const QByteArray &last, qint64 from, qint64 to);
    void fromUp(const Page &page);
    void fromDown(const Page &page);
    void ask(Side &side, int lines = Step);
    void place(Side &side, const Place &place);
    void clear();
    void trimTop();
    void trimBottom();

    Side m_up, m_down;
    std::deque<Line> m_lines;
    Filter m_filter;
    Place m_place;
    int m_first = 0, m_last = 0; // on the screen
    int m_problem = 0;
    bool m_waiting = false; // the old rows stay until there are new ones
    bool m_stopped = false;
    qint64 m_reached = 0, m_from = 0, m_to = 0;
};
