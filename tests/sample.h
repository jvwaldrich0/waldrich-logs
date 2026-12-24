// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <cstdio>

// Writes journals with invented lines, by the program of systemd that receives them from other computers.
class Sample
{
public:
    using Fields = QList<QPair<QByteArray, QByteArray>>;
    explicit Sample(const QString &file); // of a new journal, or one to go on with
    ~Sample();
    bool good() const { return m_pipe; }
    void add(qint64 at, const Fields &fields, int boot = 0); // microseconds. SAMPLE counts them
    void flush() { fflush(m_pipe); }
    int count() const { return m_count; }
    void countFrom(int count) { m_count = count; }

    static QByteArray boot(int number);
    void many(int lines, qint64 from, int boots = 4); // of a small server
    void story(qint64 now, int part); // for the pictures: 0 what happened until now, 1 what comes while somebody looks

private:
    FILE *m_pipe = nullptr;
    int m_count = 0;
    bool m_counted = true; // the lines have a field with their number
};
