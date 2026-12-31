// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

Sheet {
    id: sheet
    required property var app
    readonly property bool there: app.logs.state.notices !== undefined
    glyph: "settings"
    light: true
    title: qsTr("Preferences")
    subtitle: "Logs " + Qt.application.version
    onAccepted: open = false
    onDismissed: app.rest()
    component Words: Text { width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.12; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: Theme.px(12) }
    Rectangle {
        width: parent.width
        height: inside.height + 24
        radius: 14
        color: Theme.row
        border.color: Theme.edge
        Column {
            id: inside
            x: 14
            y: 12
            width: parent.width - 28
            spacing: 8
            Item {
                width: parent.width
                height: Theme.px(24)
                Text { anchors { left: parent.left; right: notices.left; rightMargin: 8; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: qsTr("Tell me when a service fails"); color: Theme.text; font.pixelSize: Theme.px(13) }
                Toggle { id: notices; enabled: sheet.there; anchors { right: parent.right; verticalCenter: parent.verticalCenter } label: qsTr("Tell me when a service fails"); on: sheet.app.logs.state.notices === true; onToggled: on => sheet.app.logs.tell("SetNotices", [on]) }
            }
            Words { text: sheet.there ? qsTr("One notice for each service, and no other while it goes on failing: only after an hour without a failure. What had failed before you signed in is only in the list of services.") : qsTr("The service of Waldrich Logs isn't running, so nobody is watching for failures.") }
            PillButton { visible: (sheet.app.logs.state.failures ?? []).length > 0; implicitHeight: Theme.px(28); glyph: "delete"; text: qsTr("Clear the list of failures"); onClicked: sheet.app.logs.tell("Forget") }
        }
    }
    Words { text: qsTr("Waldrich Logs only reads. How long the system keeps its log is a setting of systemd (journald.conf).") }
    buttons: PillButton { primary: true; text: qsTr("Done"); onClicked: sheet.dismiss() }
}
