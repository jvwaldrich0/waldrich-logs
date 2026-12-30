// SPDX-License-Identifier: GPL-3.0-or-later
// waldrich-logs-sample FILE many N | story | live SECONDS: a journal with invented lines
#include "sample.h"

#include <QDateTime>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc < 3)
        return 2;
    const QByteArray what = argv[2];
    const qint64 now = QDateTime::currentMSecsSinceEpoch() * 1000;
    Sample sample(QString::fromLocal8Bit(argv[1]));
    if (what == "many") {
        const int n = atoi(argv[3]);
        sample.many(n, now - qint64(n) * 210'000);
    } else if (what == "story") {
        sample.story(now, 0);
    } else if (what == "live") {
        sample.countFrom(int(now / 1'000'000 % 1'000'000'000)); // later in the same boot
        for (int i = 0; i < atoi(argv[3]); ++i) {
            sample.story(QDateTime::currentMSecsSinceEpoch() * 1000, 1);
            sample.flush();
            sleep(1);
        }
    }
    return 0;
}
