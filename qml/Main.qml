// SPDX-License-Identifier: GPL-3.0-or-later
import QtCore
import QtQuick
import QtQuick.Dialogs
import QtQuick.Window

Window {
    id: window
    required property var logs // Logs
    readonly property var lines: logs.lines
    readonly property var filter: logs.filter
    readonly property var survey: logs.survey
    readonly property bool filled: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property bool compact: width < Theme.px(760) // one thing at a time, and the side comes over it
    readonly property int sideWidth: compact ? 0 : Theme.px(222)
    readonly property bool sheetOpen: [preferences, period, question, picker, drawer].some(s => s.open)
    readonly property bool narrowed: filter.where !== "any" || filter.priority < 7 || filter.text !== "" || filter.boot !== "" || filter.since > 0 || filter.until > 0
    property bool reading: false // the chosen line with all of its fields
    property string span_ // the name of the period
    property var hushed: [] // bars that were closed
    readonly property string scopeName: filter.where === "any" ? qsTr("Everything") : filter.where === "kernel" ? qsTr("Kernel") : Say.unit(filter.unit)
    // What isn't here has to be said: a part of the log must not look like all of it
    readonly property var troubles: {
        const out = [];
        if (survey.private)
            out.push({ key: "private", text: qsTr("This isn't the whole log: you may not read the one of the system."), actions: [{ name: qsTr("How to allow it"), act: allow }] });
        else if (survey.locked)
            out.push({ key: "locked", text: qsTr("%n file(s) of the log belong to other people, and what is in them isn't here.", "", survey.locked), close: true });
        if (survey.damaged)
            out.push({ key: "damaged", text: qsTr("%n file(s) of the log are damaged, and what was in them isn't here.", "", survey.damaged), close: true });
        return out.filter(t => !hushed.includes(t.key));
    }

    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    title: scopeName + " — Logs"
    width: 1100
    height: 720
    minimumWidth: Math.max(340, Theme.px(340))
    minimumHeight: Math.max(480, Math.min(Theme.px(480), Screen.desktopAvailableHeight * 0.9))
    visible: true
    onVisibilityChanged: visibility => logs.sleep(visibility === Window.Minimized || visibility === Window.Hidden)

    function come(user, unit) {
        visibility === Window.Minimized ? showNormal() : show();
        raise();
        requestActivate();
        if (unit)
            go(user ? "user" : "system", unit, true);
    }
    // ---- What is shown
    function choose(changes) { pane.chosen = ""; reading = false; pane.pinned = true; logs.choose(changes); }
    function go(where, unit, all) { // all: without the other choices, as for a failure
        drawer.open = false;
        if (all) {
            search.text = "";
            span_ = "";
        }
        choose(all ? { where: where, unit: unit, priority: 7, boot: "", since: 0, until: 0, text: "" } : { where: where, unit: unit });
        if ((logs.state.failures ?? []).some(f => f.unit === unit && f.user === (where === "user") && !f.seen))
            logs.tell("Seen", [where === "user", unit]);
        rest();
    }
    function span(since, until, name) { span_ = name; choose({ since: since, until: until }); }
    function around(at) { // everything of that moment
        search.text = "";
        span_ = "";
        choose({ where: "any", unit: "", priority: 7, boot: "", since: 0, until: 0, text: "" });
        lines.jump(at - 2000);
    }
    function clear() { search.text = ""; choose({ priority: 7, boot: "", since: 0, until: 0, text: "" }); span_ = ""; }
    function find(text) { search.text = text ?? search.text; search.input.forceActiveFocus(); search.input.deselect(); search.input.cursorPosition = search.text.length; wait.restart(); }
    function rest() { pane.list.forceActiveFocus(); }
    function toast(text, glyph, action, run) { note.show(text, glyph, action, run); }
    function menu(all, current, at) { picker.show(all, current, i => all[i].act(), at); }
    function below(item) { return item.mapToItem(null, 0, item.height + 4); }

    function severities(at) {
        const all = [7, 6, 5, 4, 3, 2];
        menu(all.map(p => ({ name: Say.upTo(p), act: () => choose({ priority: p }) })), all.indexOf(filter.priority), at);
    }
    readonly property var spans: ({ "": qsTr("Any time"), hour: qsTr("Last hour"), today: qsTr("Today"), yesterday: qsTr("Yesterday"), week: qsTr("Last 7 days"), own: qsTr("Choose…") })
    function periods(at) {
        const to = { "": [0, 0], hour: [Date.now() - 3600000, 0], today: [logs.dayStart(0), 0], yesterday: [logs.dayStart(1), logs.dayStart(0) - 1], week: [logs.dayStart(6), 0] };
        const keys = ["", "hour", "today", "yesterday", "week", "own"];
        menu(keys.map(k => ({ name: spans[k], act: () => k === "own" ? period.show() : span(to[k][0], to[k][1], k) })), keys.indexOf(span_), at);
    }
    function boots(at) {
        const all = survey.boots ?? [];
        menu([{ name: qsTr("Every boot"), act: () => choose({ boot: "" }) }, ...all.map((b, i) => ({ name: bootName(b.id), symbol: i ? "−" + i : "", act: () => choose({ boot: b.id }) }))], all.findIndex(b => b.id === filter.boot) + 1, at);
    }
    function bootName(id) {
        const i = (survey.boots ?? []).findIndex(b => b.id === id), boot = survey.boots?.[i];
        return !boot ? qsTr("One boot") : i === 0 ? qsTr("This boot, since %1").arg(logs.moment(boot.from)) : qsTr("%1 to %2").arg(logs.moment(boot.from)).arg(logs.moment(boot.to));
    }
    function allow() {
        const command = "sudo usermod -aG systemd-journal $USER";
        question.ask(qsTr("The log of the system"), qsTr("Only an administrator can let you read it, by adding you to the group systemd-journal. Sign out and in again after that.\n\n%1").arg(command), [{ name: qsTr("Copy the command"), glyph: "content-copy", act: () => logs.copyText(command) }], "lock");
    }

    // ---- One line
    function read(cursor) { reading = true; logs.read(cursor); }
    function shut() { reading = false; rest(); }
    function lineMenu(cursor, at) {
        menu([{ name: qsTr("Details"), glyph: "info", act: () => read(cursor) }, { name: qsTr("Copy the line"), glyph: "content-copy", line: true, act: () => logs.copy(cursor, false) }, { name: qsTr("Copy everything"), glyph: "description", act: () => logs.copy(cursor, true) }], -1, at);
    }
    // ---- A file
    function exports(at) {
        menu([{ name: qsTr("Export as text"), glyph: "description", act: () => file(false) }, { name: qsTr("Export as JSON"), glyph: "data-object", act: () => file(true) }], -1, at);
    }
    function file(json) {
        const name = (filter.unit ? Say.unit(filter.unit) : filter.where === "kernel" ? "kernel" : "log") + "-" + logs.write(Date.now()).slice(0, 10);
        out.active = false;
        out.active = true;
        out.item.json = json;
        out.item.defaultSuffix = json ? "json" : "txt";
        out.item.nameFilters = [json ? qsTr("JSON, one line each (*.json)") : qsTr("Text (*.txt)")];
        out.item.selectedFile = out.item.currentFolder + "/" + encodeURIComponent(name) + (json ? ".json" : ".txt");
        out.item.open();
    }
    Loader {
        id: out
        active: false
        sourceComponent: FileDialog { property bool json; title: qsTr("Export"); fileMode: FileDialog.SaveFile; currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation); onAccepted: window.logs.save(selectedFile, json) }
    }

    Component.onCompleted: { logs.refresh(); rest(); }
    Connections {
        target: window.logs
        function onFailed(text) { window.toast(text, "error"); }
        function onCopied(text) { window.toast(qsTr("Copied: %1").arg(text.split("\n")[0].slice(0, 120)), "content-copy"); }
        function onSaved(lines, path) { window.toast(qsTr("%n line(s) written to %1", "", lines).arg(path.split("/").pop())); }
        function onOne(cursor, line) {
            if (cursor !== pane.chosen || !window.reading)
                return;
            if (line.fields === undefined) {
                window.reading = false;
                return window.toast(qsTr("This line isn't in the log any more."), "error");
            }
            detail.cursor = cursor;
            detail.line = line;
        }
    }
    Frame { id: frame; window: window; radius: 12 }

    component Key: Shortcut { enabled: !window.sheetOpen }
    Shortcut { sequences: [StandardKey.Quit, StandardKey.Close]; onActivated: window.close() }
    Key { sequences: [StandardKey.Find]; onActivated: window.find() }
    Key { sequence: "Ctrl+K"; onActivated: window.compact ? drawer.open = true : beside.item.finder.forceActiveFocus() }
    Key { sequence: "Ctrl+1"; onActivated: window.go("any", "") }
    Key { sequence: "Ctrl+2"; onActivated: window.go("kernel", "") }
    Key { sequence: "Ctrl+G"; onActivated: window.severities(window.below(severity)) }
    Key { sequence: "Ctrl+T"; onActivated: window.periods(window.below(times)) }
    Key { sequence: "Ctrl+B"; onActivated: window.boots(window.below(boot)) }
    Key { sequence: "Ctrl+0"; onActivated: window.clear() }
    Key { sequence: "Ctrl+L"; onActivated: pane.newest() }
    Key { sequences: [StandardKey.Save]; onActivated: window.exports(window.below(tools)) }
    Key { sequences: [StandardKey.Copy]; onActivated: if (pane.chosen) window.logs.copy(pane.chosen, false) }
    Key { sequence: "Ctrl+Shift+C"; onActivated: if (pane.chosen) window.logs.copy(pane.chosen, true) }
    Key { sequences: [StandardKey.Refresh]; onActivated: { window.logs.refresh(); pane.newest(); } }
    Key { sequence: "Ctrl+,"; onActivated: preferences.open = true }
    Key { sequence: "Escape"; onActivated: window.logs.saving.lines !== undefined ? window.logs.giveUp() : window.lines.busy ? window.lines.stop() : window.reading ? window.shut() : search.text ? (search.text = "", window.choose({ text: "" }), window.rest()) : window.rest() }

    Rectangle {
        anchors.fill: parent
        radius: window.filled ? 0 : 12
        color: Theme.glass(frame.blur)
        border.width: window.filled ? 0 : 1
        border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(0, 0, 0, 0.1)
    }
    Rectangle {
        visible: !window.compact
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: window.filled ? 0 : 1 }
        width: window.sideWidth - 1
        topLeftRadius: window.filled ? 0 : 11
        bottomLeftRadius: topLeftRadius
        color: Theme.side()
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.line }
    }
    MouseArea { // any empty spot moves the window
        anchors.fill: parent
        property point from
        onPressed: mouse => { from = Qt.point(mouse.x, mouse.y); window.rest(); }
        onPositionChanged: mouse => {
            if (pressed && Math.hypot(mouse.x - from.x, mouse.y - from.y) > 5)
                window.startSystemMove();
        }
        onDoubleClicked: mouse => {
            if (mouse.y < 18 + Theme.px(30))
                window.filled ? window.showNormal() : window.showMaximized();
        }
    }
    Loader { // beside
        id: beside
        active: !window.compact
        enabled: !window.sheetOpen // or Tab would leave the sheet
        anchors { left: parent.left; leftMargin: 10; top: parent.top; topMargin: 36 + Theme.px(14); bottom: parent.bottom; bottomMargin: 12 }
        width: window.sideWidth - 20
        sourceComponent: Side { app: window }
    }

    Item {
        id: main
        enabled: !window.sheetOpen
        anchors { fill: parent; leftMargin: window.sideWidth + (window.compact ? 10 : 14); rightMargin: window.compact ? 10 : 12; topMargin: 12; bottomMargin: 10 }
        Text { id: head; x: window.compact ? 78 : 4; width: Math.min(implicitWidth, parent.width - x - tools.width - 8); height: Theme.px(30); elide: Text.ElideMiddle; verticalAlignment: Text.AlignVCenter; text: window.scopeName; textFormat: Text.PlainText; color: Theme.text; font { pixelSize: Theme.px(window.compact ? 14 : 17); weight: Font.DemiBold } }
        Text { visible: !window.compact; anchors { left: head.right; leftMargin: 12; right: tools.left; rightMargin: 8 } height: Theme.px(32); elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; text: window.logs.folder || (pane.day ? window.logs.day(pane.day) : ""); textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: Theme.px(12) }
        Row {
            id: tools
            anchors.right: parent.right
            y: 1
            spacing: 2
            GlyphButton { visible: window.compact; glyph: "dns"; label: qsTr("Services"); onClicked: drawer.open = true }
            GlyphButton { glyph: "save"; label: qsTr("Export what is chosen"); onClicked: window.exports(window.below(this)) }
            GlyphButton { glyph: "settings"; label: qsTr("Preferences"); onClicked: preferences.open = true }
        }
        Flow {
            id: choices
            y: 10 + Theme.px(30)
            width: parent.width
            spacing: 6
            TextBox {
                id: search
                width: window.compact ? parent.width : Math.max(Theme.px(180), parent.width - severity.width - times.width - boot.width - (undo.visible ? undo.width + 6 : 0) - 20)
                implicitHeight: Theme.px(30)
                radius: height / 2
                hint: qsTr("Search the messages")
                room: Theme.px(28) - 8
                onEdited: wait.restart()
                onAccepted: { wait.triggered(); window.rest(); }
                input.Keys.onDownPressed: window.rest()
                Timer { id: wait; interval: 250; onTriggered: { stop(); if (search.text !== window.filter.text) window.choose({ text: search.text }); } }
                GlyphButton { anchors { right: parent.right; rightMargin: 1; verticalCenter: parent.verticalCenter } size: Theme.px(15); glyph: search.text ? "close" : "search"; label: search.text ? qsTr("Clear") : qsTr("Search"); activeFocusOnTab: false; onClicked: { search.text = ""; wait.triggered(); search.input.forceActiveFocus(); } }
            }
            Chip { id: severity; implicitHeight: Theme.px(30); glyph: "tune"; tint: Theme.accent; set: window.filter.priority < 7; text: Say.upTo(window.filter.priority); onClicked: window.severities(window.below(this)) }
            Chip { id: times; implicitHeight: Theme.px(30); glyph: "schedule"; tint: Theme.accent; set: window.filter.since > 0 || window.filter.until > 0; text: window.span_ === "own" ? [window.logs.moment(window.filter.since), window.logs.moment(window.filter.until)].map(t => t || "…").join(" – ") : window.spans[window.span_]; onClicked: window.periods(window.below(this)) }
            Chip { id: boot; implicitHeight: Theme.px(30); glyph: "power-settings-new"; tint: Theme.accent; set: window.filter.boot !== ""; text: window.filter.boot ? window.bootName(window.filter.boot) : qsTr("Every boot"); onClicked: window.boots(window.below(this)) }
            GlyphButton { id: undo; visible: severity.set || times.set || boot.set; implicitHeight: Theme.px(30); glyph: "close"; label: qsTr("Without these choices"); onClicked: window.clear() }
        }
        Rectangle { // what has to be known
            id: bar
            readonly property var one: window.troubles[0] ?? null
            property var last: ({ text: "" })
            onOneChanged: if (one) last = one
            y: choices.y + choices.height + (height > 0 ? 8 : 0)
            width: parent.width
            height: one ? inside.height + 16 : 0
            Behavior on height { NumberAnimation { duration: Theme.calm; easing.type: Easing.OutCubic } }
            clip: true
            radius: 12
            color: Qt.alpha(Theme.warning, 0.14)
            border.width: one ? 1 : 0
            border.color: Qt.alpha(Theme.warning, 0.35)
            Accessible.role: Accessible.AlertMessage
            Accessible.name: last.text
            Glyph { x: 12; y: 7 + (Theme.px(24) - height) / 2; size: Theme.px(18); name: "warning"; color: Theme.warning }
            Flow {
                id: inside
                x: 22 + Theme.px(18)
                y: 8
                width: parent.width - x - 12 - Theme.px(28)
                spacing: 8
                Text { width: Math.min(implicitWidth, inside.width); height: Math.max(implicitHeight, Theme.px(24)); verticalAlignment: Text.AlignVCenter; wrapMode: Text.Wrap; lineHeight: 1.12; text: bar.last.text; textFormat: Text.PlainText; color: Theme.text; font.pixelSize: Theme.px(12) }
                Repeater { model: bar.last.actions ?? []; PillButton { required property var modelData; opacity: 1; implicitHeight: Theme.px(24); text: modelData.name; onClicked: modelData.act() } }
            }
            GlyphButton { visible: !!bar.last.close; anchors { right: parent.right; rightMargin: 6 } y: 7 + (Theme.px(24) - height) / 2; glyph: "close"; label: qsTr("I saw it"); onClicked: window.hushed = [...window.hushed, bar.last.key] }
        }
        Item {
            id: holder
            anchors { fill: parent; topMargin: bar.y + bar.height + 8; bottomMargin: 8 + foot.height }
            readonly property bool cover: window.compact && height < Theme.px(640) // no room for both
            property real shown: window.reading ? 1 : 0
            Behavior on shown { NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }
            LineList {
                id: pane
                app: window
                width: parent.width
                height: holder.cover ? parent.height : parent.height - Math.round((detail.height + 8) * holder.shown)
                opacity: holder.cover ? 1 - holder.shown : 1
                visible: opacity > 0
                onOpened: cursor => window.read(cursor)
            }
            Detail {
                id: detail
                app: window
                width: parent.width
                height: holder.cover ? parent.height : Math.round(Math.min(Theme.px(380), parent.height * 0.48))
                y: parent.height - height * holder.shown
                opacity: holder.shown
                visible: holder.shown > 0
                enabled: window.reading
                onClosed: window.shut()
            }
            Empty {
                shown: !pane.list.count && !window.lines.busy && !holder.shown
                glyph: window.lines.problem || window.survey.private ? "lock" : window.lines.stopped ? "stop-circle" : "search"
                text: window.lines.problem ? qsTr("The log can't be read.") : window.lines.stopped ? qsTr("The search was stopped") : window.narrowed ? qsTr("No line fits these choices") : window.survey.private ? qsTr("You may not read the log of this computer") : qsTr("There is nothing in the log")
            }
        }
        Item { // what goes on
            id: foot
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: Theme.px(26)
            readonly property bool saving: window.logs.saving.lines !== undefined
            readonly property bool searching: slow.long && window.lines.busy
            Timer { id: slow; property bool long: false; interval: 250; running: window.lines.busy; onTriggered: long = true; onRunningChanged: if (running) long = false }
            Chip {
                id: live
                readonly property bool on: pane.pinned && window.lines.atEnd && !window.filter.until
                visible: !window.filter.until && !(window.survey.private && !window.lines.count)
                implicitHeight: Theme.px(26)
                glyph: on ? "pause" : "play-arrow"
                tint: Theme.good
                set: on
                text: on ? qsTr("Live") : qsTr("Go to the newest")
                onClicked: on ? pane.pinned = false : pane.newest()
            }
            Text {
                anchors { left: live.visible ? live.right : parent.left; leftMargin: 12; right: give.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                elide: Text.ElideRight
                text: foot.saving ? qsTr("Writing the file: %1 lines, %2").arg(Say.number(window.logs.saving.lines)).arg(window.logs.moment(window.logs.saving.at)) : foot.searching ? qsTr("Searching, now in %1").arg(window.logs.moment(window.lines.reached)) : window.lines.stopped ? qsTr("The search was stopped in %1").arg(window.logs.moment(window.lines.reached)) : window.lines.count && window.lines.atStart && window.lines.atEnd ? qsTr("%n line(s)", "", window.lines.count) : ""
                textFormat: Text.PlainText
                color: Theme.dim
                font { pixelSize: Theme.px(12); features: ({ "tnum": 1 }) }
            }
            PillButton {
                id: give
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                visible: foot.saving || foot.searching || window.lines.stopped
                implicitHeight: Theme.px(26)
                glyph: window.lines.stopped && !foot.saving ? "play-arrow" : "stop-circle"
                text: foot.saving ? qsTr("Cancel") : window.lines.stopped ? qsTr("Go on") : qsTr("Stop")
                onClicked: foot.saving ? window.logs.giveUp() : window.lines.stopped ? window.lines.go() : window.lines.stop()
            }
        }
    }
    WindowButtons { x: 18; y: 2.5 + Theme.px(15); window: window }

    Item { // the side over a narrow window
        id: drawer
        property bool open: false
        property real shown: open ? 1 : 0
        Behavior on shown { NumberAnimation { duration: Theme.calm; easing.type: Easing.OutCubic } }
        anchors.fill: parent
        visible: shown > 0
        z: 5
        onOpenChanged: open ? Qt.callLater(() => over.item?.finder.forceActiveFocus()) : window.rest()
        Keys.onEscapePressed: open = false
        Connections { target: window; function onCompactChanged() { drawer.open = false; } }
        MouseArea { anchors.fill: parent; hoverEnabled: true; onClicked: drawer.open = false; onWheel: {} }
        Rectangle { anchors.fill: parent; radius: window.filled ? 0 : 12; color: Theme.dark ? Qt.rgba(0, 0, 0, 0.5) : Qt.rgba(0, 0, 0, 0.24); opacity: drawer.shown }
        Rectangle {
            x: parent.width - width * drawer.shown - 8
            y: 8
            width: Math.min(parent.width - 16, Theme.px(262))
            height: parent.height - 16
            radius: 16
            opacity: drawer.shown
            color: Theme.sheet
            border.color: Theme.line
            MouseArea { anchors.fill: parent }
            Loader { id: over; active: drawer.visible; anchors { fill: parent; margins: 12 } sourceComponent: Side { app: window } }
        }
    }
    Toast { id: note; z: 60; lift: 18 + foot.height }
    PreferencesSheet { id: preferences; app: window; z: 10 }
    PeriodSheet { id: period; app: window; z: 10 }
    AskSheet { id: question; app: window }
    Picker { id: picker; onClosed: if (!drawer.open) window.rest() }

    Repeater { // the edges resize the window
        model: window.filled ? [] : [Qt.TopEdge, Qt.BottomEdge, Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge | Qt.LeftEdge, Qt.TopEdge | Qt.RightEdge, Qt.BottomEdge | Qt.LeftEdge, Qt.BottomEdge | Qt.RightEdge]
        MouseArea {
            required property int modelData
            readonly property bool atLeft: modelData & Qt.LeftEdge
            readonly property bool atRight: modelData & Qt.RightEdge
            readonly property bool atTop: modelData & Qt.TopEdge
            readonly property bool atBottom: modelData & Qt.BottomEdge
            readonly property bool corner: (atLeft || atRight) && (atTop || atBottom)
            readonly property int thick: corner ? 10 : 5
            x: atRight ? window.width - thick : atLeft ? 0 : 10
            y: atBottom ? window.height - thick : atTop ? 0 : 10
            width: atLeft || atRight ? thick : window.width - 20
            height: atTop || atBottom ? thick : window.height - 20
            cursorShape: !corner ? (atLeft || atRight ? Qt.SizeHorCursor : Qt.SizeVerCursor) : atLeft === atTop ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
            onPressed: window.startSystemResize(modelData)
        }
    }
}
