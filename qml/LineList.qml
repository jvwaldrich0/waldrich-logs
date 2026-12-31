// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The lines, the newest below. The model has only those around what is seen, and brings the others while it scrolls.
Item {
    id: pane
    required property var app
    readonly property var logs: app.logs
    readonly property var lines: logs.lines
    readonly property alias list: list
    readonly property bool narrow: width < Theme.px(560) // the message goes below
    readonly property int row: Theme.px(narrow ? 42 : 24)
    property string chosen // the cursor of a line
    property bool pinned: true // it stays at the newest line
    property var held: null // what is seen, while rows come before it
    property string day
    signal opened(string cursor)

    function report() {
        if (!list.count)
            return;
        const first = Math.max(0, list.indexAt(4, list.contentY + 1)), last = list.indexAt(4, list.contentY + list.height - 2);
        lines.look(first, last < 0 ? list.count - 1 : last);
        thumb.seen = lines.timeAt(first);
        day = lines.data(lines.index(first, 0), 260); // Day, see Lines
    }
    function hold(before) {
        const top = list.indexAt(4, list.contentY + 1), item = list.itemAtIndex(top);
        held = item ? { row: top + before, off: list.contentY - item.y } : null;
    }
    function settle() {
        if (pinned)
            list.positionViewAtEnd();
        else if (held && held.row >= 0) {
            list.forceLayout();
            const item = list.itemAtIndex(held.row);
            if (!item || Math.abs(list.contentY - item.y - held.off) > 0.5) { // the list usually does it by itself, and goes on moving
                list.positionViewAtIndex(held.row, ListView.Beginning);
                list.contentY += held.off;
            }
        }
        held = null;
        list.currentIndex = chosen ? lines.rowOf(chosen) : -1;
        report();
    }
    function choose(row) {
        if (row < 0 || row >= list.count)
            return;
        chosen = lines.cursorAt(row);
        list.currentIndex = row;
        list.positionViewAtIndex(row, ListView.Contain);
        pinned = lines.atEnd && row === list.count - 1;
        report();
        if (app.reading)
            opened(chosen);
    }
    function step(by) {
        const from = chosen ? lines.rowOf(chosen) : -1;
        choose(from < 0 ? Math.max(0, list.indexAt(4, list.contentY + list.height - 6)) : Math.max(0, Math.min(list.count - 1, from + by)));
    }
    function newest() { chosen = ""; pinned = true; lines.atEnd ? settle() : lines.newest(); }
    function oldest() { chosen = ""; pinned = false; lines.atStart ? (list.positionViewAtBeginning(), settle()) : lines.oldest(); }

    Connections {
        target: pane.lines
        function onAdding(before) { pane.hold(before); }
        function onAdded() { pane.settle(); }
        function onFilled(row) {
            pane.held = null;
            pane.pinned = row < 0;
            list.forceLayout();
            row < 0 ? list.positionViewAtEnd() : list.positionViewAtBeginning();
            list.currentIndex = pane.chosen ? pane.lines.rowOf(pane.chosen) : -1;
            pane.report();
        }
    }
    onHeightChanged: pinned ? Qt.callLater(settle) : app.reading && list.currentIndex >= 0 ? list.positionViewAtIndex(list.currentIndex, ListView.Contain) : 0 // the details open over the last rows

    ListView {
        id: list
        anchors { fill: parent; rightMargin: 8 }
        clip: true
        reuseItems: true
        acceptedButtons: Qt.NoButton
        boundsBehavior: Flickable.StopAtBounds
        highlightFollowsCurrentItem: false
        cacheBuffer: 240
        currentIndex: -1
        activeFocusOnTab: true
        model: pane.lines
        onContentYChanged: pane.report()
        onMovementStarted: pane.pinned = false
        onMovementEnded: { pane.pinned = atYEnd && pane.lines.atEnd; pane.report(); }
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Lines")
        Keys.onUpPressed: pane.step(-1)
        Keys.onDownPressed: pane.step(1)
        Keys.onReturnPressed: { if (!pane.chosen) pane.step(0); pane.opened(pane.chosen); }
        Keys.onEnterPressed: { if (!pane.chosen) pane.step(0); pane.opened(pane.chosen); }
        Keys.onPressed: event => {
            const page = Math.max(1, Math.floor(height / pane.row) - 1);
            if (event.key === Qt.Key_PageDown || event.key === Qt.Key_PageUp)
                pane.step(event.key === Qt.Key_PageDown ? page : -page);
            else if (event.key === Qt.Key_Home)
                pane.oldest();
            else if (event.key === Qt.Key_End)
                pane.newest();
            else if (event.key === Qt.Key_Menu && pane.chosen)
                pane.app.lineMenu(pane.chosen, mapToItem(null, 60, 60));
            else if (event.text && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) && event.text > " " && event.key !== Qt.Key_Delete)
                pane.app.find(event.text); // typing is searching
            else
                return;
            event.accepted = true;
        }
        delegate: Item {
            id: line
            required property int index
            required property string message
            required property string source
            required property int priority
            required property string clock
            required property string day
            required property bool newDay
            readonly property bool on: ListView.isCurrentItem
            width: list.width
            height: pane.row
            Accessible.role: Accessible.ListItem
            Accessible.name: clock + " " + source + ": " + message
            Accessible.selected: on
            Accessible.onPressAction: { pane.choose(index); pane.opened(pane.chosen); }
            Rectangle {
                anchors { fill: parent; topMargin: 0.5; bottomMargin: 0.5 }
                radius: 7
                color: line.on ? Qt.alpha(Theme.accent, Theme.dark ? 0.26 : 0.18) : over.containsMouse ? Theme.hover : line.priority <= 3 ? Qt.alpha(Theme.danger, 0.08) : "transparent"
                border.width: line.on && list.activeFocus ? 1.5 : 0
                border.color: Theme.accent
            }
            Rectangle { x: 4; y: 5; width: 3; height: parent.height - 10; radius: 1.5; color: Say.tint(line.priority) }
            Text { id: clock; x: 14; y: pane.narrow ? Theme.px(4) : (parent.height - height) / 2; text: line.clock; color: Theme.dim; font { pixelSize: Theme.px(11); features: ({ "tnum": 1 }) } }
            Text {
                x: 14 + Theme.px(58)
                y: pane.narrow ? Theme.px(4) : (parent.height - height) / 2
                width: pane.narrow ? parent.width - x - 8 : Theme.px(118)
                elide: Text.ElideRight
                text: line.source
                textFormat: Text.PlainText
                color: Theme.dim
                font.pixelSize: Theme.px(11)
            }
            Text {
                x: pane.narrow ? 14 : 24 + Theme.px(58) + Theme.px(118)
                y: pane.narrow ? Theme.px(21) : (parent.height - height) / 2
                width: parent.width - x - (date.visible ? date.width + 16 : 8)
                elide: Text.ElideRight
                maximumLineCount: 1
                clip: true
                text: line.message
                textFormat: Text.PlainText
                color: Say.ink(line.priority)
                font { family: "monospace"; pixelSize: Theme.px(12) }
            }
            Rectangle { visible: line.newDay && line.index > 0; width: parent.width; height: 1; color: Theme.line }
            Text { id: date; visible: line.newDay && line.index > 0; anchors { right: parent.right; rightMargin: 10 } y: Theme.px(4); text: visible ? pane.logs.day(line.day) : ""; textFormat: Text.PlainText; color: Theme.dim; font { pixelSize: Theme.px(11); weight: Font.DemiBold } }
            MouseArea {
                id: over
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: mouse => {
                    list.forceActiveFocus();
                    pane.chosen = pane.lines.cursorAt(line.index);
                    list.currentIndex = line.index;
                    pane.pinned = false;
                    mouse.button === Qt.RightButton ? pane.app.lineMenu(pane.chosen, mapToItem(null, mouse.x, mouse.y)) : pane.opened(pane.chosen);
                }
            }
        }
    }
    TimeThumb { id: thumb; list: list; logs: pane.logs; onMoved: pane.pinned = list.atYEnd && pane.lines.atEnd }
}
