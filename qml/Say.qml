// SPDX-License-Identifier: GPL-3.0-or-later
pragma Singleton
import QtQuick

// What things of the log are called, and their colors.
QtObject {
    function severity(priority) { return [qsTr("Emergency"), qsTr("Alert"), qsTr("Critical"), qsTr("Error"), qsTr("Warning"), qsTr("Notice"), qsTr("Information"), qsTr("Debugging")][priority] ?? ""; }
    function upTo(priority) { return ({ 0: qsTr("Only emergencies"), 1: qsTr("Alerts and worse"), 2: qsTr("Critical and worse"), 3: qsTr("Errors and worse"), 4: qsTr("Warnings and worse"), 5: qsTr("Notices and worse"), 6: qsTr("Without debugging") })[priority] ?? qsTr("Every severity"); }
    function tint(priority) { return priority <= 3 ? Theme.danger : priority === 4 ? Theme.warning : priority === 5 ? Theme.accent : "transparent"; }
    function ink(priority) { return priority <= 3 ? Theme.danger : priority === 4 ? Theme.warning : priority === 7 ? Theme.dim : Theme.text; }
    function unit(name) { return name.replace(/\.service$/, "").replace(/@\*$/, "").replace(/^dbus-:\*-/, "").replace(/\\x2d/g, "-"); }
    function number(n) { return Number(n).toLocaleString(Qt.locale(), "f", 0); }
}
