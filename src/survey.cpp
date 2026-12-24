// SPDX-License-Identifier: GPL-3.0-or-later
#include "survey.h"
#include "text.h"

#include <QDir>
#include <QFile>
#include <QSet>
#include <QtEndian>
#include <algorithm>
#include <unistd.h>

using namespace Qt::StringLiterals;

// A file that ends before its last object lost lines. libsystemd opens it all the same, and shows only the rest.
// The places are those of https://systemd.io/JOURNAL_FILE_FORMAT
static bool cut(const QString &path)
{
    QFile file(path);
    const auto number = [&file](qint64 at) {
        quint64 raw = 0;
        return file.seek(at) && file.read(reinterpret_cast<char *>(&raw), sizeof raw) == sizeof raw ? qFromLittleEndian(raw) : 0;
    };
    if (!file.open(QFile::ReadOnly | QFile::Unbuffered))
        return false;
    const quint64 last = number(136); // tail_object_offset, 0 in a file without lines
    if (!last)
        return false;
    const quint64 size = last < quint64(file.size()) ? number(qint64(last) + 8) : 0;
    return !size || size > quint64(file.size()) - last;
}

Files Survey::look(const QString &folder)
{
    Files out;
    const QStringList folders = Journal::folders(folder);
    for (const QString &one : folders) {
        const QDir dir(one);
        const QByteArray at = QFile::encodeName(one);
        if (access(at.constData(), R_OK | X_OK) != 0) {
            if (access(at.constData(), F_OK) == 0) {
                ++out.all;
                ++out.locked;
                out.system = true;
            }
            continue;
        }
        const QStringList names = dir.entryList({u"*.journal"_s, u"*.journal~"_s}, QDir::Files | QDir::System | QDir::Hidden);
        for (const QString &name : names) {
            const QByteArray path = QFile::encodeName(dir.filePath(name));
            ++out.all;
            if (access(path.constData(), R_OK) != 0) {
                if (access(path.constData(), F_OK) != 0) { // it was rotated away in between
                    --out.all;
                    continue;
                }
                ++out.locked;
                out.system |= name.startsWith("system"_L1);
                continue;
            }
            // libsystemd leaves out what it can't open, and says nothing
            const char *paths[] = {path.constData(), nullptr};
            sd_journal *journal = nullptr;
            const int got = sd_journal_open_files(&journal, paths, 0);
            sd_journal_close(journal);
            if ((got < 0 ? got != -ENOENT : cut(dir.filePath(name))) && access(path.constData(), F_OK) == 0)
                ++out.damaged;
        }
    }
    return out;
}

Survey Survey::make(const QString &folder, const std::atomic<bool> *stop)
{
    Survey out;
    out.files = look(folder);
    const Journal journal(folder);
    sd_journal *j = journal.get();
    if (!j)
        return out;
    const QSet<QByteArray> boots = journal.unique("_BOOT_ID", stop);
    for (const QByteArray &id : boots) {
        if (stop && *stop)
            return out;
        Boot boot{QString::fromLatin1(id)};
        sd_journal_flush_matches(j);
        sd_journal_add_match(j, QByteArray("_BOOT_ID=" + id).constData(), 0);
        if (sd_journal_seek_head(j) >= 0 && sd_journal_next(j) > 0)
            boot.from = journal.at();
        if (sd_journal_seek_tail(j) >= 0 && sd_journal_previous(j) > 0)
            boot.to = journal.at();
        if (boot.from)
            out.boots << boot;
    }
    std::sort(out.boots.begin(), out.boots.end(), [](const Boot &a, const Boot &b) { return a.from > b.from; });
    sd_journal_flush_matches(j);
    const auto services = [&](std::initializer_list<const char *> fields) {
        QSet<QString> all;
        for (const char *field : fields) {
            const QSet<QByteArray> names = journal.unique(field, stop);
            for (const QByteArray &name : names)
                if (name.endsWith(".service") && Journal::isUnit(name)) // UNIT can be written by anybody
                    all.insert(Text::family(QString::fromLatin1(name)));
        }
        QStringList list(all.cbegin(), all.cend());
        list.sort(Qt::CaseInsensitive);
        return list;
    };
    out.system = services({"_SYSTEMD_UNIT", "UNIT"});
    out.user = services({"_SYSTEMD_USER_UNIT", "USER_UNIT"});
    return out;
}
