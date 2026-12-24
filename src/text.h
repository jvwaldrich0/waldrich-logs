// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArrayView>
#include <QString>

// What is in a log was written by anybody. It is only shown and saved as plain letters: everything that a terminal or a
// text view would obey (escapes, other control characters, marks that turn the direction of the text) becomes a visible sign.
namespace Text
{
QString safe(QStringView text, bool lines); // lines: line ends and tabs stay
QString line(QByteArrayView bytes, qsizetype most); // for a row: one line, cut after that many letters
}
