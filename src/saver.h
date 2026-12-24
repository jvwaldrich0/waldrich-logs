// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "journal.h"

#include <atomic>
#include <functional>

// Lines as text and as JSON, for a file or the clipboard.
namespace Saver
{
enum Kind { Text, Json };
struct Result {
    qint64 lines = 0;
    QString problem; // of the disk
    bool stopped = false;
};
QByteArray text(const Journal &journal); // the line where the journal is, like journalctl -o short-iso-precise
QByteArray json(const Journal &journal); // like journalctl -o json
// Everything that fits the filter, from the first to the last, not only what is in the window. The file is only there when it is whole.
Result save(const QString &folder, const Filter &filter, const QString &path, Kind kind, const std::atomic<bool> &stop, const std::function<void(qint64 lines, qint64 at)> &tell);
}
