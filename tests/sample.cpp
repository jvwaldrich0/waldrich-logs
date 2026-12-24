// SPDX-License-Identifier: GPL-3.0-or-later
#include "sample.h"

#include <QRandomGenerator>
#include <QtEndian>
#include <unistd.h>

Sample::Sample(const QString &file)
{
    // The size when it rotates is said here: otherwise it comes from the size of the disk
    m_pipe = popen(("SYSTEMD_LOG_LEVEL=err exec /usr/lib/systemd/systemd-journal-remote --max-file-size=8M --max-use=4G --keep-free=1 --max-files=1000 --output='" + file.toUtf8() + "' - >/dev/null 2>&1").constData(), "w");
}

Sample::~Sample()
{
    if (m_pipe)
        pclose(m_pipe);
}

QByteArray Sample::boot(int number)
{
    return QByteArray::number(0xb0070000 + number, 16).rightJustified(32, 'a');
}

void Sample::add(qint64 at, const Fields &fields, int boot)
{
    const int n = m_count++;
    QByteArray out = "__REALTIME_TIMESTAMP=" + QByteArray::number(at) + "\n__MONOTONIC_TIMESTAMP=" + QByteArray::number(5'000'000 + n * qint64(1000)) + "\n_BOOT_ID=" + Sample::boot(boot)
        + "\n_MACHINE_ID=" + QByteArray(32, '1') + (m_counted ? "\nSAMPLE=" + QByteArray::number(n) : QByteArray()) + '\n';
    for (const auto &[name, value] : fields) {
        out += name;
        if (std::all_of(value.cbegin(), value.cend(), [](char c) { return uchar(c) >= 32 && uchar(c) < 127; })) {
            out += '=' + value + '\n';
        } else { // of any bytes: the length goes first
            const quint64 size = qToLittleEndian(quint64(value.size()));
            out += '\n' + QByteArray(reinterpret_cast<const char *>(&size), 8) + value + '\n';
        }
    }
    out += '\n';
    fwrite(out.constData(), 1, size_t(out.size()), m_pipe);
}

void Sample::many(int lines, qint64 from, int boots)
{
    QRandomGenerator any(7);
    const QByteArray me = QByteArray::number(getuid());
    const QList<QByteArray> system{"nginx", "postgresql", "sshd", "backup", "NetworkManager", "cron@daily"}, user{"photo-sync", "plasma-kwin_x11", "dolphin"};
    qint64 at = from;
    for (int i = 0; i < lines; ++i) {
        at += any.bounded(1, 400'000);
        const int boot = int(qint64(i) * boots / lines);
        const QByteArray priority = QByteArray::number(QList<int>{6, 6, 6, 6, 6, 5, 5, 4, 3, 7, 2}.at(any.bounded(11)));
        const int kind = any.bounded(20);
        Fields f{{"_HOSTNAME", "orchid"}, {"PRIORITY", priority}};
        const QByteArray unit = system.at(any.bounded(int(system.size()))), own = user.at(any.bounded(int(user.size())));
        if (kind < 12)
            f << Fields{{"_UID", "0"}, {"_PID", QByteArray::number(any.bounded(300, 30000))}, {"_SYSTEMD_UNIT", unit + ".service"}, {"_SYSTEMD_CGROUP", "/system.slice/" + unit}, {"SYSLOG_IDENTIFIER", unit}, {"_TRANSPORT", "stdout"}, {"MESSAGE", "Request " + QByteArray::number(i) + " took " + QByteArray::number(any.bounded(900)) + " ms for client " + QByteArray::number(any.bounded(255))}};
        else if (kind < 15)
            f << Fields{{"_UID", kind == 14 ? QByteArray("4242") : me}, {"_PID", "900"}, {"_SYSTEMD_UNIT", "user@" + me + ".service"}, {"_SYSTEMD_USER_UNIT", own + ".service"}, {"_COMM", own.left(15)}, {"_TRANSPORT", "journal"}, {"MESSAGE", "Opened the folder number " + QByteArray::number(any.bounded(5000))}};
        else if (kind == 15)
            f << Fields{{"_TRANSPORT", "kernel"}, {"SYSLOG_IDENTIFIER", "kernel"}, {"MESSAGE", "usb 1-" + QByteArray::number(any.bounded(9)) + ": new high-speed USB device"}};
        else if (kind == 16)
            f << Fields{{"_UID", "0"}, {"_PID", "1"}, {"_SYSTEMD_CGROUP", "/init.scope"}, {"_SYSTEMD_UNIT", "init.scope"}, {"UNIT", unit + ".service"}, {"SYSLOG_IDENTIFIER", "systemd"}, {"_TRANSPORT", "journal"}, {"MESSAGE", "Started " + unit + ".service."}};
        else if (kind == 17)
            f << Fields{{"_UID", me}, {"_PID", "800"}, {"USER_UNIT", own + ".service"}, {"SYSLOG_IDENTIFIER", "systemd"}, {"_TRANSPORT", "journal"}, {"MESSAGE", "Started " + own + ".service."}};
        else if (kind == 18)
            f << Fields{{"_UID", any.bounded(2) ? QByteArray("0") : me}, {any.bounded(2) ? "OBJECT_SYSTEMD_UNIT" : "OBJECT_SYSTEMD_USER_UNIT", any.bounded(2) ? unit + ".service" : own + ".service"}, {"SYSLOG_IDENTIFIER", "watcher"}, {"MESSAGE", QByteArray("Olá, a operação número ") + QByteArray::number(i) + " terminou"}};
        else
            f << Fields{{"_UID", any.bounded(2) ? QByteArray("0") : me}, {any.bounded(2) ? "COREDUMP_UNIT" : "COREDUMP_USER_UNIT", any.bounded(2) ? unit + ".service" : own + ".service"}, {"MESSAGE_ID", "fc2e22bc6ee647b6b90729ab34a250b1"}, {"SYSLOG_IDENTIFIER", "systemd-coredump"}, {"MESSAGE", "Process 77 of user 0 dumped core."}};
        add(at, f, boot);
    }
}

void Sample::story(qint64 now, int part)
{
    m_counted = false;
    struct Entry { qint64 at; Fields fields; int boot; };
    QList<Entry> all;
    const auto say = [&](double ago, int boot, const char *unit, const char *source, int pid, int priority, const char *text, Fields more = {}) {
        Fields f{{"_HOSTNAME", "orchid"}, {"PRIORITY", QByteArray::number(priority)}, {"SYSLOG_IDENTIFIER", source}, {"MESSAGE", text}};
        if (*unit)
            f << Fields{{"_SYSTEMD_UNIT", QByteArray(unit) + ".service"}, {"_SYSTEMD_CGROUP", "/system.slice/" + QByteArray(unit) + ".service"}, {"_TRANSPORT", "stdout"}, {"_UID", "0"}, {"_PID", QByteArray::number(pid)}};
        else if (!strcmp(source, "kernel"))
            f << Fields{{"_TRANSPORT", "kernel"}};
        all.append({now - qint64(ago * 1e6), f << more, boot});
    };
    const auto systemd = [&](double ago, int boot, const char *unit, int priority, const QByteArray &text) {
        all.append({now - qint64(ago * 1e6), {{"_HOSTNAME", "orchid"}, {"PRIORITY", QByteArray::number(priority)}, {"SYSLOG_IDENTIFIER", "systemd"}, {"_PID", "1"}, {"_UID", "0"}, {"_SYSTEMD_CGROUP", "/init.scope"}, {"_TRANSPORT", "journal"}, {"UNIT", QByteArray(unit) + ".service"}, {"MESSAGE", text}}, boot});
    };
    const auto user = [&](double ago, int boot, const char *unit, const char *source, int priority, const char *text) {
        const QByteArray me = QByteArray::number(getuid());
        all.append({now - qint64(ago * 1e6), {{"_HOSTNAME", "orchid"}, {"PRIORITY", QByteArray::number(priority)}, {"SYSLOG_IDENTIFIER", source}, {"_PID", "2204"}, {"_UID", me}, {"_SYSTEMD_UNIT", "user@" + me + ".service"}, {"_SYSTEMD_USER_UNIT", QByteArray(unit) + ".service"}, {"_TRANSPORT", "stdout"}, {"MESSAGE", text}}, boot});
    };
    const auto write = [&] {
        std::stable_sort(all.begin(), all.end(), [](const Entry &a, const Entry &b) { return a.at < b.at; });
        for (const Entry &one : std::as_const(all))
            add(one.at, one.fields, one.boot);
    };
    if (part == 1) {
        say(0, 2, "nginx", "nginx", 812, 6, "10.0.0.23 \"GET /photos/2026 HTTP/2.0\" 200 18344");
        say(0, 2, "greenhouse", "greenhouse", 1190, 6, "humidity 61 %, temperature 22.4 °C");
        return write();
    }
    const double day = 86400;
    for (int d = 9; d >= 0; --d) {
        const double base = d * day + 6000;
        const int boot = d > 6 ? 0 : d > 0 ? 1 : 2;
        if (d == 9 || d == 6 || d == 0) {
            say(base + 40, boot, "", "kernel", 0, 6, "Linux version 6.18.9 (build@orchid)");
            say(base + 39, boot, "", "kernel", 0, 6, "usb 1-4: new high-speed USB device number 3 using xhci_hcd");
            say(base + 38, boot, "", "kernel", 0, 4, "nvme nvme0: missing or invalid SUBNQN field.");
            for (const char *unit : {"NetworkManager", "postgresql", "nginx", "greenhouse"})
                systemd(base + 30, boot, unit, 6, QByteArray("Started ") + unit + ".service.");
        }
        for (int i = 0; i < 120; ++i) {
            const double ago = base - i * 45;
            say(ago, boot, "nginx", "nginx", 812, 6, i % 7 ? "10.0.0.23 \"GET /photos HTTP/2.0\" 200 9127" : "10.0.0.41 \"GET /favicon.ico HTTP/2.0\" 404 153");
            if (i % 5 == 0)
                say(ago - 3, boot, "greenhouse", "greenhouse", 1190, 6, "humidity 63 %, temperature 22.1 °C");
            if (i % 11 == 0)
                say(ago - 7, boot, "postgresql", "postgres", 655, 6, "checkpoint complete: wrote 41 buffers (0.3%)");
            if (i % 17 == 0)
                say(ago - 9, boot, "NetworkManager", "NetworkManager", 640, 6, "<info>  dhcp4 (enp5s0): state changed new lease, address=10.0.0.7");
            if (i % 23 == 0)
                user(ago - 12, boot, "photo-sync", "photo-sync", 6, "214 photos are the same on both sides");
        }
    }
    say(310, 2, "greenhouse", "greenhouse", 1190, 4, "the sensor of bed 3 answers slowly (840 ms)");
    systemd(262, 2, "backup", 6, "Starting backup.service: Nightly copy to the shed...");
    say(261, 2, "backup", "backup", 4410, 6, "comparing 48,211 files with /mnt/shed/orchid");
    say(256, 2, "backup", "backup", 4410, 4, "/mnt/shed is slow: 3 tries for photos/2026/12");
    say(243, 2, "backup", "backup", 4410, 3, "/mnt/shed/orchid/photos/2026/12: No space left on device (needed 2.1 GB, free 0.4 GB)", {{"CODE_FILE", "copy.c"}, {"CODE_LINE", "318"}, {"CODE_FUNC", "copy_folder"}, {"ERRNO", "28"}, {"_COMM", "backup"}, {"_EXE", "/usr/bin/backup"}, {"_CMDLINE", "/usr/bin/backup --to /mnt/shed/orchid"}});
    say(242, 2, "backup", "backup", 4410, 3, "nothing was removed from the last good copy");
    systemd(241, 2, "backup", 5, "backup.service: Main process exited, code=exited, status=1/FAILURE");
    systemd(240, 2, "backup", 4, "backup.service: Failed with result 'exit-code'.");
    systemd(239, 2, "backup", 3, "Failed to start backup.service: Nightly copy to the shed.");
    say(180, 2, "sshd", "sshd", 5120, 6, "Accepted publickey for ana from 10.0.0.23 port 50122");
    say(150, 2, "nginx", "nginx", 812, 4, "upstream timed out while reading from 127.0.0.1:8080, client: 10.0.0.41");
    for (int i = 0; i < 12; ++i)
        say(140 - i * 11, 2, i % 3 ? "nginx" : "greenhouse", i % 3 ? "nginx" : "greenhouse", i % 3 ? 812 : 1190, 6, i % 3 ? "10.0.0.23 \"GET /photos/2026 HTTP/2.0\" 200 18344" : "humidity 62 %, temperature 22.3 °C");
    write();
}
