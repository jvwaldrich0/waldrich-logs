// SPDX-License-Identifier: GPL-3.0-or-later
#include "text.h"

#include <QRegularExpression>

using namespace Qt::StringLiterals;

QString Text::safe(QStringView text, bool lines)
{
    QString out;
    out.reserve(text.size());
    for (const QChar one : text) {
        const char16_t c = one.unicode();
        if (lines && (c == '\n' || c == '\t'))
            out += one;
        else if (c < 0x20)
            out += QChar(0x2400 + c); // ␛
        else if (c == 0x7f)
            out += QChar(0x2421);
        else if ((c >= 0x80 && c < 0xa0) || c == 0xad || c == 0x61c || c == 0x180e || c == 0x200b || c == 0x200e || c == 0x200f || (c >= 0x2028 && c <= 0x202e) || (c >= 0x2060 && c <= 0x206f) || c == 0xfeff || (c >= 0xfff0 && c < 0xfffc))
            out += u"<U+%1>"_s.arg(uint(c), 4, 16, QChar(u'0')).toUpper();
        else if (c == 0xdb40) // the first half of the invisible letters U+E0000 to U+E00FF
            out += QChar(0xfffd);
        else if (c >= 0xdc00 && c < 0xe000 && (out.isEmpty() || !out.back().isHighSurrogate()))
            out += QChar(0xfffd);
        else
            out += one;
    }
    return out;
}

QString Text::line(QByteArrayView bytes, qsizetype most)
{
    // a letter has at most 4 bytes, so what is far behind the last one that is shown isn't even decoded
    const bool cut = bytes.size() > most * 4;
    QString text = QString::fromUtf8(cut ? bytes.first(most * 4) : bytes);
    while (text.endsWith(u'\n') || text.endsWith(u' '))
        text.chop(1);
    const bool more = cut || text.size() > most;
    if (text.size() > most)
        text.truncate(text.at(most - 1).isHighSurrogate() ? most - 1 : most);
    text.replace(u'\t', u' ').replace(u'\n', QChar(0x23ce)); // ⏎
    text = safe(text, false);
    return more ? text + QChar(0x2026) : text;
}

QString Text::family(const QString &unit)
{
    static const QRegularExpression instance(u"@(?=[^@]*(?:[0-9a-f]{8}|[0-9]{5}|[0-9][-_][0-9]))[^@]*\\.service$"_s), caller(u"^dbus-:[0-9.]+-([^@]+)@[0-9]+\\.service$"_s);
    return QString(unit).replace(instance, u"@*.service"_s).replace(caller, u"dbus-:*-\\1@*.service"_s);
}

QString Text::name(const QString &unit)
{
    QString out = family(unit);
    for (const auto &end : {".service"_L1, "@*"_L1})
        if (out.endsWith(end))
            out.chop(end.size());
    if (out.startsWith("dbus-:*-"_L1))
        out.remove(0, 8);
    return out.replace("\\x2d"_L1, "-"_L1);
}
