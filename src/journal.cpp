// SPDX-License-Identifier: GPL-3.0-or-later
#include "journal.h"
#include "text.h"

#include <QFile>
#include <QFileInfo>
#include <csignal>
#include <cstring>
#include <fnmatch.h>
#include <sys/mman.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
constexpr size_t Threshold = 1 << 20; // of a compressed value, more isn't unpacked for the list and the search
struct sigaction s_before;

void bus(int signal, siginfo_t *info, void *context)
{
    // As libsystemd does in its own programs: zeros take the place of the page that isn't there any more, and the reader finds a damaged file.
    static const long page = sysconf(_SC_PAGESIZE);
    if (info->si_code == BUS_ADRERR || info->si_code == BUS_OBJERR || info->si_code == BUS_MCEERR_AR) {
        void *at = reinterpret_cast<void *>(reinterpret_cast<uintptr_t>(info->si_addr) & ~uintptr_t(page - 1));
        if (mmap(at, size_t(page), PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == at)
            return;
    }
    if (s_before.sa_flags & SA_SIGINFO && s_before.sa_sigaction)
        return s_before.sa_sigaction(signal, info, context);
    ::signal(SIGBUS, SIG_DFL); // it comes again, and ends the program
}
}

Needle::Needle(const QString &text)
    : m_text(text)
{
    if (std::all_of(text.cbegin(), text.cend(), [](QChar c) { return c.unicode() < 0x80; }))
        m_low = text.toLatin1().toLower();
}

bool Needle::in(QByteArrayView message) const
{
    if (m_text.isEmpty())
        return true;
    if (m_low.isEmpty())
        return QString::fromUtf8(message).contains(m_text, Qt::CaseInsensitive);
    if (message.size() < m_low.size())
        return false;
    if (m_buffer.size() < message.size())
        m_buffer.resize(message.size() * 2);
    char *low = m_buffer.data();
    const char *from = message.data();
    for (qsizetype i = 0, n = message.size(); i < n; ++i) // simple enough for the compiler to do 16 at once
        low[i] = from[i] >= 'A' && from[i] <= 'Z' ? char(from[i] + 32) : from[i];
    return memmem(low, size_t(message.size()), m_low.constData(), size_t(m_low.size()));
}

Journal::Journal(const QString &folder)
{
    const int out = folder.isEmpty() ? sd_journal_open(&m_journal, SD_JOURNAL_LOCAL_ONLY) : sd_journal_open_directory(&m_journal, QFile::encodeName(folder).constData(), 0);
    if (out < 0) {
        m_journal = nullptr;
        m_problem = -out;
        return;
    }
    sd_journal_set_data_threshold(m_journal, Threshold);
}

Journal::~Journal()
{
    sd_journal_close(m_journal);
}

void Journal::apply(const Filter &filter)
{
    if (!m_journal)
        return;
    sd_journal_flush_matches(m_journal);
    const auto match = [this](const QByteArray &text) { sd_journal_add_match(m_journal, text.constData(), size_t(text.size())); };
    const auto either = [this] { sd_journal_add_disjunction(m_journal); };
    const auto also = [this] { sd_journal_add_conjunction(m_journal); };
    const QByteArray unit = filter.unit.toUtf8(), me = "_UID=" + QByteArray::number(getuid());
    const auto units = [&](const char *field) { // or all of its family
        match(QByteArray(field) + '=' + unit);
        if (!unit.contains('*'))
            return;
        for (const QByteArray &name : unique(field))
            if (fnmatch(unit.constData(), name.constData(), FNM_NOESCAPE) == 0)
                match(QByteArray(field) + '=' + name);
    };
    // the groups are those of journalctl --unit and --user-unit (its debug log prints them)
    switch (filter.where) {
    case Filter::Any:
        break;
    case Filter::Kernel:
        match("_TRANSPORT=kernel");
        also();
        break;
    case Filter::System:
        units("_SYSTEMD_UNIT");
        either();
        match("_SYSTEMD_CGROUP=/init.scope");
        units("UNIT");
        either();
        match("_UID=0");
        units("OBJECT_SYSTEMD_UNIT");
        either();
        match("MESSAGE_ID=fc2e22bc6ee647b6b90729ab34a250b1"); // a crash
        units("COREDUMP_UNIT");
        also();
        break;
    case Filter::User:
        units("_SYSTEMD_USER_UNIT");
        match(me);
        either();
        units("USER_UNIT");
        match(me);
        either();
        units("OBJECT_SYSTEMD_USER_UNIT");
        match(me);
        match("_UID=0");
        either();
        units("COREDUMP_USER_UNIT");
        match(me);
        match("_UID=0");
        also();
        break;
    }
    if (!filter.boot.isEmpty())
        match("_BOOT_ID=" + filter.boot.toLatin1());
    if (filter.priority < 7)
        for (int i = 0; i <= filter.priority; ++i)
            match("PRIORITY=" + QByteArray::number(i));
}

QSet<QByteArray> Journal::unique(const char *field, const std::atomic<bool> *stop) const
{
    QSet<QByteArray> out;
    const void *data;
    size_t size;
    if (sd_journal_query_unique(m_journal, field) < 0)
        return out;
    const qsizetype name = qsizetype(strlen(field)) + 1;
    while (!(stop && *stop) && sd_journal_enumerate_available_unique(m_journal, &data, &size) > 0)
        if (qsizetype(size) > name)
            out.insert(QByteArray(static_cast<const char *>(data) + name, qsizetype(size) - name));
    return out;
}

qint64 Journal::at() const
{
    uint64_t out = 0;
    return sd_journal_get_realtime_usec(m_journal, &out) < 0 ? 0 : qint64(out);
}

QByteArray Journal::cursor() const
{
    char *text = nullptr;
    if (sd_journal_get_cursor(m_journal, &text) < 0)
        return {};
    const QByteArray out(text);
    free(text);
    return out;
}

QByteArrayView Journal::data(const char *field) const
{
    const void *data;
    size_t size;
    if (sd_journal_get_data(m_journal, field, &data, &size) < 0)
        return {};
    const size_t name = strlen(field) + 1;
    return size < name ? QByteArrayView() : QByteArrayView(static_cast<const char *>(data) + name, qsizetype(size - name));
}

Line Journal::line() const
{
    Line out;
    out.cursor = cursor();
    out.at = at();
    if (const QByteArrayView p = data("PRIORITY"); p.size() == 1 && p[0] >= '0' && p[0] <= '7')
        out.priority = p[0] - '0';
    for (const char *name : {"SYSLOG_IDENTIFIER", "_COMM", "_EXE"})
        if (out.source = Text::line(data(name), 80); !out.source.isEmpty())
            break;
    out.message = Text::line(data("MESSAGE"), 600);
    return out;
}

QList<Field> Journal::fields(qsizetype most) const
{
    QList<Field> out;
    sd_journal_set_data_threshold(m_journal, 64 << 20);
    const void *data;
    size_t size;
    sd_journal_restart_data(m_journal);
    int step;
    while ((step = sd_journal_enumerate_available_data(m_journal, &data, &size)) > 0) {
        const QByteArrayView all(static_cast<const char *>(data), qsizetype(size));
        const qsizetype sign = all.indexOf('=');
        if (sign > 0)
            out.append({all.first(sign).toByteArray(), all.sliced(sign + 1).first(qMin(all.size() - sign - 1, most)).toByteArray(), all.size() - sign - 1});
    }
    sd_journal_set_data_threshold(m_journal, Threshold);
    return out;
}

QStringList Journal::folders(const QString &folder)
{
    if (!folder.isEmpty())
        return {folder};
    QFile id(u"/etc/machine-id"_s);
    if (!id.open(QFile::ReadOnly))
        return {};
    const QString machine = QString::fromLatin1(id.readLine().trimmed());
    QStringList out;
    for (const auto &root : {u"/var/log/journal/"_s, u"/run/log/journal/"_s})
        if (QFileInfo::exists(root + machine))
            out << root + machine;
    return out;
}

bool Journal::isUnit(QByteArrayView name)
{
    return !name.isEmpty() && name.size() < 256 && std::all_of(name.begin(), name.end(), [](char c) { return c && (isalnum(uchar(c)) || strchr(":-_.\\@", c)); });
}

void Journal::guard()
{
    struct sigaction action = {};
    action.sa_sigaction = bus;
    action.sa_flags = SA_SIGINFO;
    sigaction(SIGBUS, &action, &s_before);
}
