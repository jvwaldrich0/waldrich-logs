// SPDX-License-Identifier: GPL-3.0-or-later
#include "saver.h"
#include "text.h"

#include <QDateTime>
#include <QFile>
#include <QMap>
#include <QSaveFile>
#include <QStringDecoder>

using namespace Qt::StringLiterals;

namespace
{
constexpr qsizetype Most = 64 << 20; // of one value

// Only letters that do nothing anywhere: no control characters, not even those of 8 bits, and no marks of direction.
void quote(QByteArray &out, QStringView text)
{
    out += '"';
    for (const QChar one : text) {
        const char16_t c = one.unicode();
        if (c == '"' || c == '\\')
            (out += '\\') += char(c);
        else if (c >= 0x20 && c < 0x7f)
            out += char(c);
        else if (c == '\n')
            out += "\\n";
        else if (c < 0xa0 || c == 0xad || c == 0x61c || c == 0x180e || (c >= 0x200b && c <= 0x200f) || (c >= 0x2028 && c <= 0x202e) || (c >= 0x2060 && c <= 0x206f) || c == 0xfeff || (c >= 0xd800 && c < 0xe000))
            out += "\\u" + QByteArray::number(c, 16).rightJustified(4, '0');
        else
            out += one == QChar(0) ? QByteArray("\\u0000") : QString(one).toUtf8();
    }
    out += '"';
}

void value(QByteArray &out, const QByteArray &bytes)
{
    QStringDecoder decode(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString text = decode(bytes);
    if (!decode.hasError())
        return quote(out, text);
    out += '['; // what isn't text: its bytes, as journalctl does
    for (qsizetype i = 0; i < bytes.size(); ++i) {
        if (i)
            out += ',';
        out += QByteArray::number(uchar(bytes[i]));
    }
    out += ']';
}
}

QByteArray Saver::text(const Journal &journal)
{
    const qint64 at = journal.at();
    const QDateTime when = QDateTime::fromMSecsSinceEpoch(at / 1000);
    const int off = when.offsetFromUtc() / 60;
    QString out = when.toString(u"yyyy-MM-ddTHH:mm:ss"_s) + u".%1%2%3:%4 "_s.arg(at % 1000000, 6, 10, QChar(u'0')).arg(QChar(off < 0 ? u'-' : u'+')).arg(qAbs(off) / 60, 2, 10, QChar(u'0')).arg(qAbs(off) % 60, 2, 10, QChar(u'0'));
    const auto field = [&](const char *name) { return ::Text::safe(QString::fromUtf8(journal.data(name)), false); };
    if (const QString host = field("_HOSTNAME"); !host.isEmpty())
        out += host + u' ';
    QString source = field("SYSLOG_IDENTIFIER");
    if (source.isEmpty())
        source = field("_COMM");
    out += source.isEmpty() ? u"unknown"_s : source;
    QString pid = field("_PID");
    if (pid.isEmpty())
        pid = field("SYSLOG_PID");
    if (!pid.isEmpty())
        out += u'[' + pid + u']';
    out += u": "_s;
    const qsizetype room = out.size();
    QString message = ::Text::safe(QString::fromUtf8(journal.data("MESSAGE")), true);
    message.replace(u'\n', u'\n' + QString(room, u' ')); // so that no line of a message looks like one of the log
    return (out + message).toUtf8() + '\n';
}

QByteArray Saver::json(const Journal &journal)
{
    QByteArray out = "{\"__CURSOR\":";
    quote(out, QString::fromLatin1(journal.cursor()));
    out += ",\"__REALTIME_TIMESTAMP\":\"" + QByteArray::number(journal.at()) + '"';
    uint64_t up;
    sd_id128_t boot;
    if (sd_journal_get_monotonic_usec(journal.get(), &up, &boot) >= 0)
        out += ",\"__MONOTONIC_TIMESTAMP\":\"" + QByteArray::number(qulonglong(up)) + '"';
    QMap<QByteArray, QByteArrayList> all; // a field can be there more than once
    const QList<Field> fields = journal.fields(Most);
    for (const Field &one : fields)
        all[one.name] << one.value;
    for (auto it = all.cbegin(); it != all.cend(); ++it) {
        out += ',';
        quote(out, QString::fromUtf8(it.key()));
        out += ':';
        if (it->size() == 1) {
            value(out, it->constFirst());
            continue;
        }
        for (qsizetype i = 0; i < it->size(); ++i) {
            out += i ? ',' : '[';
            value(out, it->at(i));
        }
        out += ']';
    }
    return out + "}\n";
}

Saver::Result Saver::save(const QString &folder, const Filter &filter, const QString &path, Kind kind, const std::atomic<bool> &stop, const std::function<void(qint64, qint64)> &tell)
{
    Result out;
    QSaveFile file(path);
    if (!file.open(QFile::WriteOnly)) {
        out.problem = file.errorString();
        return out;
    }
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner); // a log isn't for everybody
    Journal journal(folder);
    if (sd_journal *j = journal.get()) {
        sd_journal_set_data_threshold(j, Most);
        journal.apply(filter);
        const Needle needle(filter.text);
        filter.since ? sd_journal_seek_realtime_usec(j, uint64_t(filter.since)) : sd_journal_seek_head(j);
        for (qint64 seen = 1; sd_journal_next(j) > 0; ++seen) {
            const qint64 at = journal.at();
            if (filter.until && at > filter.until)
                break;
            if (seen % 1024 == 0) {
                if (stop) {
                    out.stopped = true;
                    file.cancelWriting();
                    return out;
                }
                tell(out.lines, at);
            }
            if (!filter.text.isEmpty() && !needle.in(journal.data("MESSAGE")))
                continue;
            if (file.write(kind == Json ? json(journal) : text(journal)) < 0)
                break;
            ++out.lines;
        }
    } else {
        out.problem = qt_error_string(journal.problem());
        file.cancelWriting();
        return out;
    }
    if (!file.commit())
        out.problem = file.errorString();
    return out;
}
