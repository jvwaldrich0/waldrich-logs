// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "lines.h"
#include "survey.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QLocale>
#include <QUrl>
#include <QVariantMap>

// What the window works with: the lines, what can be chosen, one line with all of its fields, files, and what the service knows.
class Logs : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(Lines *lines READ lines CONSTANT)
    Q_PROPERTY(QString folder READ folder CONSTANT) // of another journal than the one of this computer
    Q_PROPERTY(qreal pace READ pace CONSTANT)
    Q_PROPERTY(QVariantMap filter READ filter NOTIFY filterChanged) // {where, unit, priority, boot, since, until, text}, times in milliseconds
    Q_PROPERTY(QVariantMap survey READ survey NOTIFY surveyChanged) // {boots: [{id, from, to}], system, user, all, locked, damaged, private}
    Q_PROPERTY(QVariantMap state READ state NOTIFY stateChanged) // of the service, empty without it
    Q_PROPERTY(QVariantMap saving READ saving NOTIFY savingChanged) // {lines, at} while a file is written

public:
    explicit Logs(const QString &folder = {}, QObject *parent = nullptr);
    ~Logs() override;

    Lines *lines() { return &m_lines; }
    QString folder() const { return m_folder; }
    qreal pace() const;
    QVariantMap filter() const;
    QVariantMap survey() const { return m_survey; }
    QVariantMap state() const { return m_state; }
    QVariantMap saving() const { return m_saving; }

    Q_INVOKABLE void choose(const QVariantMap &changes); // what isn't in it stays as it is
    Q_INVOKABLE void refresh(); // what can be chosen
    Q_INVOKABLE void read(const QString &cursor); // answered with one()
    Q_INVOKABLE void copy(const QString &cursor, bool whole); // the line, or all of its fields
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE void save(const QUrl &file, bool json);
    Q_INVOKABLE void giveUp();
    Q_INVOKABLE void sleep(bool on) { m_lines.sleep(on); }
    Q_INVOKABLE void tell(const QString &method, const QVariantList &arguments = {}); // to the service

    Q_INVOKABLE QString day(const QString &iso) const; // "Thursday, 24 December 2026"
    Q_INVOKABLE QString moment(double ms) const; // "24 Dec 2026 14:03"
    Q_INVOKABLE double time(const QString &text) const; // "2026-12-24 14:03", 0 when it isn't one
    Q_INVOKABLE QString write(double ms) const; // the same, back
    Q_INVOKABLE double dayStart(int daysAgo) const;

Q_SIGNALS:
    void filterChanged();
    void surveyChanged();
    void stateChanged();
    void savingChanged();
    void one(const QString &cursor, const QVariantMap &line); // empty when it isn't in the journal any more
    void copied(const QString &text);
    void saved(double lines, const QString &path);
    void failed(const QString &text);

private Q_SLOTS:
    void fetch();

private:
    const QString m_folder;
    const QLocale m_locale;
    Lines m_lines;
    QVariantMap m_survey, m_state, m_saving;
    QFutureWatcher<Survey> m_look;
    std::atomic<bool> m_stop = false, m_end = false;
};
