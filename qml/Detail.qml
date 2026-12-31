// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// One line with everything that the system noted about it. All of it is plain text: nothing is a link, and nothing is run.
Rectangle {
    id: detail
    required property var app
    property var line: null // see Logs::read
    property string cursor
    readonly property int priority: { const p = field("PRIORITY"); return /^[0-7]$/.test(p) ? +p : 6; }
    readonly property string unit: field("UNIT") || field("_SYSTEMD_UNIT")
    readonly property string userUnit: field("USER_UNIT") || field("_SYSTEMD_USER_UNIT")
    readonly property string service: userUnit || unit // those of the person are inside of one of the system
    readonly property bool known: /\.service$/.test(service) && !(app.filter.where !== "any" && app.filter.unit === service)
    function field(name) { return line?.fields.find(f => f.name === name)?.value ?? ""; }
    signal closed
    radius: 14
    color: Theme.card
    border.color: Theme.edge
    onLineChanged: body.contentY = 0
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("The chosen line")

    component Plain: TextEdit { // it can be selected and copied
        readOnly: true
        textFormat: TextEdit.PlainText
        wrapMode: TextEdit.Wrap
        selectByMouse: true
        color: Theme.text
        selectionColor: Qt.alpha(Theme.accent, 0.5)
        selectedTextColor: Theme.text
        font { family: "monospace"; pixelSize: Theme.px(12) }
        Keys.onEscapePressed: detail.closed()
    }
    Rectangle { x: 14; y: Theme.px(14); width: 9; height: 9; radius: 4.5; color: detail.priority <= 5 ? Say.tint(detail.priority) : Theme.faint }
    Text {
        anchors { left: parent.left; leftMargin: 31; right: does.left; rightMargin: 8 }
        y: Theme.px(10)
        elide: Text.ElideRight
        text: [Say.severity(detail.priority), detail.field("SYSLOG_IDENTIFIER") || detail.field("_COMM"), detail.line?.when ?? ""].filter(t => t).join("  ·  ")
        textFormat: Text.PlainText
        color: Theme.dim
        font { pixelSize: Theme.px(12); features: ({ "tnum": 1 }) }
    }
    Row {
        id: does
        anchors { right: parent.right; rightMargin: 8 }
        y: 4
        GlyphButton { glyph: "content-copy"; label: qsTr("Copy the line"); onClicked: detail.app.logs.copy(detail.cursor, false) }
        GlyphButton { glyph: "description"; label: qsTr("Copy everything"); onClicked: detail.app.logs.copy(detail.cursor, true) }
        GlyphButton { glyph: "close"; label: qsTr("Close"); onClicked: detail.closed() }
    }
    Flickable {
        id: body
        anchors { fill: parent; topMargin: 8 + Theme.px(28); leftMargin: 14; rightMargin: 6; bottomMargin: 8 }
        contentHeight: all.height + 8
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        acceptedButtons: Qt.NoButton
        activeFocusOnTab: true
        Keys.onUpPressed: contentY = Math.max(0, contentY - 40)
        Keys.onDownPressed: contentY = Math.max(0, Math.min(contentHeight - height, contentY + 40))
        Keys.onEscapePressed: detail.closed()
        Column {
            id: all
            width: body.width - 14
            spacing: 10
            Plain { width: parent.width; text: detail.line?.message ?? ""; font.pixelSize: Theme.px(13); Accessible.name: qsTr("Message") }
            Flow {
                width: parent.width
                spacing: 6
                Chip { visible: detail.known; glyph: "dns"; text: qsTr("Only %1").arg(Say.unit(detail.service)); onClicked: detail.app.go(detail.userUnit ? "user" : "system", detail.service) }
                Chip { visible: detail.app.narrowed; glyph: "schedule"; text: qsTr("What happened around it"); onClicked: detail.app.around(detail.line.at) }
            }
            Column {
                width: parent.width
                spacing: 3
                Repeater {
                    model: detail.line?.fields.filter(f => f.name !== "MESSAGE") ?? []
                    Item {
                        id: one
                        required property var modelData
                        readonly property bool below: width < Theme.px(460)
                        width: parent.width
                        height: value.y + value.height
                        Text { id: name; width: one.below ? parent.width : Theme.px(190); elide: Text.ElideRight; text: one.modelData.name; textFormat: Text.PlainText; color: Theme.dim; font { family: "monospace"; pixelSize: Theme.px(11) } }
                        Plain { id: value; x: one.below ? 0 : Theme.px(200); y: one.below ? name.height : 0; width: parent.width - x; font.pixelSize: Theme.px(11); text: one.modelData.value + (one.modelData.cut ? "\n" + qsTr("… (%1 bytes in all; an exported file has them)").arg(Say.number(one.modelData.size)) : ""); Accessible.name: one.modelData.name }
                    }
                }
            }
        }
    }
    Thumb { list: body }
}
