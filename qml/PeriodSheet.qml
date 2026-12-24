// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

Sheet {
    id: sheet
    required property var app
    readonly property real since: app.logs.time(from.text)
    readonly property real until: app.logs.time(to.text)
    readonly property bool fine: (since > 0 || !from.text.trim()) && (until > 0 || !to.text.trim()) && (since > 0 || until > 0) && !(since > 0 && until > 0 && until <= since)
    glyph: "schedule"
    title: qsTr("From one time to another")
    subtitle: qsTr("Year-month-day hour:minute")
    first: from.input
    onDismissed: app.rest()
    onAccepted: apply()
    function show() {
        from.text = app.logs.write(app.filter.since || app.logs.dayStart(0));
        to.text = app.logs.write(app.filter.until);
        open = true;
    }
    function apply() {
        if (!fine)
            return;
        open = false;
        app.span(since, until, "own");
        app.rest();
    }
    TextBox { id: from; width: parent.width; label: qsTr("From"); hint: qsTr("the beginning"); onAccepted: sheet.apply() }
    TextBox { id: to; width: parent.width; label: qsTr("To"); hint: qsTr("now"); onAccepted: sheet.apply() }
    buttons: [
        PillButton { primary: true; enabled: sheet.fine; text: qsTr("Show"); onClicked: sheet.apply() },
        PillButton { text: qsTr("Cancel"); onClicked: sheet.dismiss() }
    ]
}
