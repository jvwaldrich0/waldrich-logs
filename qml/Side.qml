// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Whose lines are shown: of everything, of the kernel, or of one service.
Item {
    id: side
    required property var app
    readonly property var survey: app.logs.survey
    readonly property alias finder: finder.input
    readonly property var rows: {
        const wanted = finder.text.trim().toLowerCase(), fits = name => name.toLowerCase().includes(wanted);
        const out = wanted ? [] : [{ where: "any", unit: "", name: qsTr("Everything"), glyph: "terminal" }, { where: "kernel", unit: "", name: qsTr("Kernel"), glyph: "developer-board" }];
        const failed = (app.logs.state.failures ?? []).filter(f => fits(f.unit));
        if (failed.length)
            out.push({ head: qsTr("Failed") }, ...failed.map(f => ({ where: f.user ? "user" : "system", unit: f.unit, name: f.name, glyph: f.running ? "sync" : "error", failure: f })));
        for (const [where, head, units] of [["system", qsTr("Services of the system"), survey.system ?? []], ["user", qsTr("Your services"), survey.user ?? []]]) {
            const found = units.filter(fits);
            if (found.length)
                out.push({ head: head, count: found.length }, ...found.map(unit => ({ where: where, unit: unit, name: Say.unit(unit), glyph: where === "user" ? "person" : "dns" })));
        }
        return out;
    }
    TextBox {
        id: finder
        width: parent.width
        implicitHeight: Theme.px(32)
        hint: qsTr("Find a service")
        room: Theme.px(28) - 8
        input.Keys.onEscapePressed: { text = ""; side.app.rest(); }
        input.Keys.onDownPressed: { list.currentIndex = side.rows.findIndex(r => !r.head); list.forceActiveFocus(); }
        onAccepted: { const first = side.rows.find(r => !r.head); if (first) side.app.go(first.where, first.unit); }
        GlyphButton { anchors { right: parent.right; rightMargin: 2; verticalCenter: parent.verticalCenter } size: Theme.px(14); glyph: finder.text ? "close" : "search"; label: finder.text ? qsTr("Clear") : qsTr("Find a service"); activeFocusOnTab: false; onClicked: finder.text ? finder.text = "" : finder.input.forceActiveFocus() }
    }
    ListView {
        id: list
        anchors { fill: parent; topMargin: finder.height + 8 }
        clip: true
        reuseItems: true
        acceptedButtons: Qt.NoButton
        boundsBehavior: Flickable.StopAtBounds
        highlightFollowsCurrentItem: false
        currentIndex: -1
        activeFocusOnTab: true
        property real kept: 0
        onContentYChanged: if (moving) kept = contentY
        model: side.rows
        onModelChanged: Qt.callLater(() => { if (kept > 0 && !finder.text) contentY = Math.min(kept, Math.max(0, contentHeight - height)); })
        function step(by) {
            let i = currentIndex + by;
            while (i >= 0 && i < count && side.rows[i].head)
                i += by;
            if (i < 0)
                return finder.input.forceActiveFocus();
            if (i < count) {
                currentIndex = i;
                positionViewAtIndex(i, ListView.Contain);
            }
        }
        function open() { const row = side.rows[currentIndex]; if (row && !row.head) side.app.go(row.where, row.unit, !!row.failure); }
        Keys.onUpPressed: step(-1)
        Keys.onDownPressed: step(1)
        Keys.onReturnPressed: open()
        Keys.onEnterPressed: open()
        Keys.onSpacePressed: open()
        Keys.onEscapePressed: side.app.rest()
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Services")
        delegate: Item {
            id: row
            required property int index
            required property var modelData
            readonly property bool head: modelData.head !== undefined
            readonly property var failure: modelData.failure ?? null
            readonly property bool on: !head && side.app.filter.where === modelData.where && side.app.filter.unit === modelData.unit
            readonly property bool fresh: !!failure && !failure.seen
            width: list.width
            height: Theme.px(head ? 34 : 30)
            Accessible.role: head ? Accessible.StaticText : Accessible.Button
            Accessible.name: head ? modelData.head : modelData.name
            Accessible.selected: on
            Accessible.onPressAction: { list.currentIndex = index; list.open(); }
            Rectangle { visible: !row.head; anchors { fill: parent; topMargin: 1; bottomMargin: 1 } radius: 10; color: row.on ? Qt.alpha(Theme.accent, Theme.dark ? 0.26 : 0.18) : over.containsMouse ? Theme.hover : "transparent"; border.width: row.ListView.isCurrentItem && list.activeFocus ? 2 : 0; border.color: Theme.accent }
            Text { visible: row.head; anchors { left: parent.left; leftMargin: 10; right: parent.right; rightMargin: Theme.px(40); bottom: parent.bottom; bottomMargin: 6 } elide: Text.ElideRight; text: row.modelData.head ?? ""; textFormat: Text.PlainText; color: Theme.dim; font { pixelSize: Theme.px(11); weight: Font.DemiBold } }
            Glyph { visible: !row.head; x: 9; anchors.verticalCenter: parent.verticalCenter; size: Theme.px(16); name: row.modelData.glyph ?? ""; color: row.failure ? (row.failure.running ? Theme.warning : Theme.danger) : row.on ? Theme.accent : Theme.dim }
            Text { visible: !row.head; anchors { left: parent.left; leftMargin: 18 + Theme.px(16); right: count.left; rightMargin: 4; verticalCenter: parent.verticalCenter } elide: Text.ElideMiddle; text: row.modelData.name ?? ""; textFormat: Text.PlainText; color: Theme.text; font { pixelSize: Theme.px(13); weight: row.fresh ? Font.DemiBold : Font.Normal } }
            Text { id: count; anchors { right: parent.right; rightMargin: 10; bottom: row.head ? parent.bottom : undefined; bottomMargin: 6; verticalCenter: row.head ? undefined : parent.verticalCenter } text: row.head ? row.modelData.count ?? "" : row.failure && row.failure.times > 1 ? Say.number(row.failure.times) + "×" : ""; color: Theme.dim; font { pixelSize: Theme.px(11); features: ({ "tnum": 1 }) } }
            MouseArea { id: over; anchors.fill: parent; enabled: !row.head; hoverEnabled: true; onClicked: { list.currentIndex = row.index; list.open(); } }
            Tip { shown: over.containsMouse && !!row.failure; above: false; text: row.failure ? [row.failure.reason, row.failure.at ? side.app.logs.moment(row.failure.at) : ""].filter(t => t).join(" ") : "" }
        }
    }
    Thumb { list: list }
    Empty { shown: finder.text !== "" && !side.rows.length; glyph: "search"; text: qsTr("No service has this name") }
}
