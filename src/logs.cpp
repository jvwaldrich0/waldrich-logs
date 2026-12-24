// SPDX-License-Identifier: GPL-3.0-or-later
#include "logs.h"
#include "saver.h"
#include "text.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QtConcurrentRun>

using namespace Qt::StringLiterals;

namespace
{
const QString Name = QStringLiteral(APP_ID), Path = u"/Logs"_s;
constexpr qsizetype Shown = 20'000, Copied = 4 << 20; // letters of a field on the screen, bytes in the clipboard

// Dates have a language of their own in the settings of the system. Asking the C library fails when that isn't generated.
QLocale ofTimes()
{
    for (const char *name : {"LC_ALL", "LC_TIME", "LANG"})
        if (const QString value = qEnvironmentVariable(name); !value.isEmpty())
            return QLocale(value);
    return QLocale::c();
}

// The line of that cursor, or nothing when it isn't there any more
template<typename F>
auto at(const QString &folder, const QString &cursor, F then) -> decltype(then(std::declval<const Journal &>()))
{
    const Journal journal(folder);
    const QByteArray place = cursor.toLatin1();
    if (sd_journal *j = journal.get(); j && sd_journal_seek_cursor(j, place.constData()) >= 0 && sd_journal_next(j) > 0 && sd_journal_test_cursor(j, place.constData()) > 0)
        return then(journal);
    return {};
}
}

Logs::Logs(const QString &folder, QObject *parent)
    : QObject(parent)
    , m_folder(folder)
    , m_locale(ofTimes())
    , m_lines(folder)
{
    connect(&m_look, &QFutureWatcher<Survey>::finished, this, [this] {
        const Survey found = m_look.result();
        QVariantList boots;
        for (const Boot &boot : found.boots)
            boots << QVariantMap{{u"id"_s, boot.id}, {u"from"_s, double(boot.from / 1000)}, {u"to"_s, double(boot.to / 1000)}};
        m_survey = {{u"boots"_s, boots}, {u"system"_s, found.system}, {u"user"_s, found.user}, {u"all"_s, found.files.all}, {u"locked"_s, found.files.locked}, {u"damaged"_s, found.files.damaged}, {u"private"_s, found.files.system}};
        Q_EMIT surveyChanged();
    });
    auto bus = QDBusConnection::sessionBus();
    bus.connect(Name, Path, Name, u"Changed"_s, this, SLOT(fetch()));
    auto *watcher = new QDBusServiceWatcher(Name, bus, QDBusServiceWatcher::WatchForRegistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &Logs::fetch);
    if (folder.isEmpty())
        fetch(); // this starts the service, if it isn't running
}

Logs::~Logs()
{
    m_stop = m_end = true;
    m_look.waitForFinished();
    QThreadPool::globalInstance()->waitForDone();
}

qreal Logs::pace() const
{
    return qBound(0.0, QSettings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + u"/kdeglobals"_s, QSettings::IniFormat).value(u"KDE/AnimationDurationFactor"_s, 1.0).toDouble(), 4.0);
}

// ---- What is shown

QVariantMap Logs::filter() const
{
    const Filter &f = m_lines.filter();
    static const QStringList names{u"any"_s, u"system"_s, u"user"_s, u"kernel"_s};
    return {{u"where"_s, names.at(f.where)}, {u"unit"_s, f.unit}, {u"priority"_s, f.priority}, {u"boot"_s, f.boot}, {u"since"_s, double(f.since / 1000)}, {u"until"_s, double(f.until / 1000)}, {u"text"_s, f.text}};
}

void Logs::choose(const QVariantMap &changes)
{
    Filter f = m_lines.filter();
    if (changes.contains(u"where"_s)) {
        const QString where = changes.value(u"where"_s).toString();
        f.where = where == "system"_L1 ? Filter::System : where == "user"_L1 ? Filter::User : where == "kernel"_L1 ? Filter::Kernel : Filter::Any;
        f.unit = changes.value(u"unit"_s).toString();
    }
    if (changes.contains(u"priority"_s))
        f.priority = qBound(0, changes.value(u"priority"_s).toInt(), 7);
    if (changes.contains(u"boot"_s))
        f.boot = changes.value(u"boot"_s).toString();
    if (changes.contains(u"since"_s))
        f.since = qint64(changes.value(u"since"_s).toDouble()) * 1000;
    if (changes.contains(u"until"_s))
        f.until = qint64(changes.value(u"until"_s).toDouble()) * 1000;
    if (changes.contains(u"text"_s))
        f.text = changes.value(u"text"_s).toString();
    m_lines.show(f);
    Q_EMIT filterChanged();
}

void Logs::refresh()
{
    if (!m_look.isRunning())
        m_look.setFuture(QtConcurrent::run([folder = m_folder, end = &m_end] { return Survey::make(folder, end); }));
}

// ---- One line

void Logs::read(const QString &cursor)
{
    QtConcurrent::run([folder = m_folder, cursor] {
        return at(folder, cursor, [](const Journal &journal) {
            QVariantList rows;
            QString message;
            const QList<Field> fields = journal.fields(Shown * 4);
            for (const Field &field : fields) {
                QString value = Text::safe(QString::fromUtf8(field.value), true);
                const bool cut = field.size > field.value.size() || value.size() > Shown;
                value.truncate(Shown);
                if (field.name == "MESSAGE" && message.isEmpty())
                    message = value;
                rows << QVariantMap{{u"name"_s, Text::safe(QString::fromUtf8(field.name), false)}, {u"value"_s, value}, {u"cut"_s, cut}, {u"size"_s, double(field.size)}};
            }
            // what the program said first, then what the system knows of it
            std::stable_sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) {
                const QString x = a.toMap().value(u"name"_s).toString(), y = b.toMap().value(u"name"_s).toString();
                return x.startsWith(u'_') != y.startsWith(u'_') ? y.startsWith(u'_') : x < y;
            });
            const qint64 time = journal.at();
            return QVariantMap{{u"message"_s, message}, {u"fields"_s, rows}, {u"at"_s, double(time / 1000)}, {u"when"_s, QDateTime::fromMSecsSinceEpoch(time / 1000).toString(u"yyyy-MM-dd HH:mm:ss"_s) + u".%1"_s.arg(time % 1000000, 6, 10, QChar(u'0'))}};
        });
    }).then(this, [this, cursor](const QVariantMap &line) { Q_EMIT one(cursor, line); });
}

void Logs::copy(const QString &cursor, bool whole)
{
    QtConcurrent::run([folder = m_folder, cursor, whole] {
        return at(folder, cursor, [whole](const Journal &journal) {
            QString out = QString::fromUtf8(Saver::text(journal)).trimmed();
            if (!whole)
                return out;
            const QList<Field> fields = journal.fields(Copied);
            for (const Field &field : fields)
                out += u'\n' + Text::safe(QString::fromUtf8(field.name), false) + u'=' + Text::safe(QString::fromUtf8(field.value), true);
            return out;
        });
    }).then(this, [this](const QString &text) {
        if (text.isEmpty())
            Q_EMIT failed(tr("This line isn't in the log any more."));
        else
            copyText(text);
    });
}

void Logs::copyText(const QString &text)
{
    QGuiApplication::clipboard()->setText(text);
    Q_EMIT copied(text);
}

// ---- A file

void Logs::save(const QUrl &file, bool json)
{
    if (!m_saving.isEmpty())
        return;
    if (!file.isLocalFile())
        return void(Q_EMIT failed(tr("Only a folder of this computer can take the file.")));
    const QString path = file.toLocalFile();
    m_stop = false;
    m_saving = {{u"lines"_s, 0.0}, {u"at"_s, 0.0}};
    Q_EMIT savingChanged();
    QtConcurrent::run([this, folder = m_folder, filter = m_lines.filter(), path, json] {
        QElapsedTimer since;
        since.start();
        return Saver::save(folder, filter, path, json ? Saver::Json : Saver::Text, m_stop, [&](qint64 lines, qint64 at) {
            if (since.elapsed() < 100)
                return;
            since.restart();
            QMetaObject::invokeMethod(this, [this, lines, at] {
                m_saving = {{u"lines"_s, double(lines)}, {u"at"_s, double(at / 1000)}};
                Q_EMIT savingChanged();
            });
        });
    }).then(this, [this, path](const Saver::Result &result) {
        m_saving.clear();
        Q_EMIT savingChanged();
        if (!result.problem.isEmpty())
            Q_EMIT failed(tr("The file wasn't written: %1").arg(result.problem));
        else if (!result.stopped)
            Q_EMIT saved(double(result.lines), path);
    });
}

void Logs::giveUp()
{
    m_stop = true;
}

// ---- The service

void Logs::fetch()
{
    auto *watch = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(Name, Path, Name, u"State"_s)), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch] {
        watch->deleteLater();
        m_state = QJsonDocument::fromJson(watch->reply().arguments().value(0).toString().toUtf8()).object().toVariantMap();
        Q_EMIT stateChanged();
    });
}

void Logs::tell(const QString &method, const QVariantList &arguments)
{
    auto call = QDBusMessage::createMethodCall(Name, Path, Name, method);
    call.setArguments(arguments);
    QDBusConnection::sessionBus().asyncCall(call);
}

// ---- Words for times

QString Logs::day(const QString &iso) const
{
    const QString text = m_locale.toString(QDate::fromString(iso, Qt::ISODate), QLocale::LongFormat);
    return text.isEmpty() ? text : text.at(0).toUpper() + text.mid(1);
}

QString Logs::moment(double ms) const
{
    const QDateTime when = QDateTime::fromMSecsSinceEpoch(qint64(ms));
    return ms > 0 ? m_locale.toString(when.date(), u"d MMM yyyy"_s) + u' ' + when.toString(u"HH:mm"_s) : QString();
}

double Logs::time(const QString &text) const
{
    const QString plain = text.simplified();
    for (const auto &format : {u"yyyy-MM-dd HH:mm"_s, u"yyyy-MM-dd HH:mm:ss"_s, u"yyyy-MM-dd H:mm"_s, u"yyyy-MM-dd"_s})
        if (const QDateTime when = QDateTime::fromString(plain, format); when.isValid() && when.toMSecsSinceEpoch() > 0)
            return double(when.toMSecsSinceEpoch());
    return 0;
}

QString Logs::write(double ms) const
{
    return ms > 0 ? QDateTime::fromMSecsSinceEpoch(qint64(ms)).toString(u"yyyy-MM-dd HH:mm"_s) : QString();
}

double Logs::dayStart(int daysAgo) const
{
    return double(QDate::currentDate().addDays(-daysAgo).startOfDay().toMSecsSinceEpoch());
}
