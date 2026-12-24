// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QList>
#include <QSet>
#include <QString>
#include <atomic>
#include <systemd/sd-journal.h>

// Which lines are wanted. The same choices of journalctl find the same lines.
struct Filter {
    enum Where { Any, System, User, Kernel };
    Where where = Any; // System and User: of the service in unit
    QString unit; // or a family of them, see Text::family
    int priority = 7; // this one and worse
    QString boot; // its id
    qint64 since = 0, until = 0; // microseconds since 1970, 0: without limit
    QString text; // in the message, upper and lower case are the same
    bool operator==(const Filter &) const = default;
};

struct Line {
    QByteArray cursor; // its place, also after the journal rotated
    qint64 at = 0; // microseconds since 1970
    int priority = 6;
    QString source, message; // ready to be shown, see Text
};

struct Field {
    QByteArray name, value;
    qsizetype size = 0; // of the whole value, of which there may only be a part here
};

// The text that is looked for.
class Needle
{
public:
    explicit Needle(const QString &text);
    bool in(QByteArrayView message) const;

private:
    QString m_text;
    QByteArray m_low; // when it is only ASCII
    mutable QByteArray m_buffer;
};

// The journal, read only. One object is for one thread.
class Journal
{
public:
    explicit Journal(const QString &folder = {}); // the one of this computer without a folder
    ~Journal();
    Journal(const Journal &) = delete;
    Journal &operator=(const Journal &) = delete;
    sd_journal *get() const { return m_journal; }
    int problem() const { return m_problem; } // errno

    void apply(const Filter &filter); // without the time and the text. A place has to be looked for after it
    qint64 at() const;
    QByteArray cursor() const;
    QSet<QByteArray> unique(const char *field, const std::atomic<bool> *stop = nullptr) const; // all that is written in it
    QByteArrayView data(const char *field) const; // until the next call
    Line line() const;
    QList<Field> fields(qsizetype most) const; // each value up to that many bytes

    static QStringList folders(const QString &folder); // where the files are
    static bool isUnit(QByteArrayView name); // a name that systemd allows
    static void guard(); // a file that gets shorter while it is read doesn't end the program

private:
    sd_journal *m_journal = nullptr;
    int m_problem = 0;
};
