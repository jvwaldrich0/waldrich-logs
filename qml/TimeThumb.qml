// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Where the list is in the time of the whole log, as most of its lines aren't here. Dragging it goes to another time.
Item {
    id: bar
    required property ListView list
    required property var logs
    readonly property var lines: logs.lines
    readonly property bool whole: lines.atStart && lines.atEnd // everything is in the list: it is a usual scroll bar
    readonly property real span: Math.max(1, lines.to - lines.from)
    property real seen: 0 // the time of the first row on the screen
    readonly property real place: whole ? (list.contentY - list.originY) / Math.max(1, list.contentHeight - list.height) : lines.atEnd && list.atYEnd ? 1 : lines.atStart && list.atYBeginning ? 0 : Math.max(0, Math.min(1, (seen - lines.from) / span))
    readonly property real at: Math.max(0, Math.min(1, area.pressed ? area.to : place))
    signal moved
    parent: list.parent
    visible: list.visible && list.count > 0 && !(whole && list.contentHeight <= list.height)
    anchors { top: list.top; bottom: list.bottom; right: list.right; rightMargin: -6 }
    width: 14
    Rectangle {
        id: thumb
        x: 5
        width: 5
        radius: 2.5
        height: Math.max(34, bar.whole ? bar.height * bar.list.height / bar.list.contentHeight : 34)
        y: bar.at * (bar.height - height)
        color: area.pressed || area.containsMouse ? Theme.dim : Theme.faint
    }
    MouseArea {
        id: area
        property real to: 0
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        function move(y) {
            to = Math.max(0, Math.min(1, (y - thumb.height / 2) / (bar.height - thumb.height)));
            if (bar.whole) {
                bar.list.contentY = bar.list.originY + to * (bar.list.contentHeight - bar.list.height);
                bar.moved();
            }
        }
        onPressed: mouse => move(mouse.y)
        onPositionChanged: mouse => { if (pressed) move(mouse.y); }
        onReleased: {
            if (!bar.whole)
                to >= 1 ? bar.lines.newest() : to <= 0 ? bar.lines.oldest() : bar.lines.jump(bar.lines.from + to * bar.span);
        }
    }
    Rectangle { // the time that is under the mouse
        visible: area.pressed && !bar.whole
        anchors { right: parent.left; rightMargin: 8 }
        y: Math.max(0, Math.min(bar.height - height, thumb.y + thumb.height / 2 - height / 2))
        width: words.implicitWidth + 24
        height: Theme.px(30)
        radius: height / 2
        color: Theme.dark ? "#0b0b0d" : "#2c2c30"
        border.color: Qt.rgba(1, 1, 1, 0.12)
        Text { id: words; anchors.centerIn: parent; text: bar.logs.moment(bar.lines.from + area.to * bar.span); color: "#f5f5f7"; font.pixelSize: Theme.px(12); font.features: ({ "tnum": 1 }) }
    }
}
