pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Quickshell
import "../components"
import ".."

ColumnLayout {
    id: root
    width: 470
    spacing: 14
    property string confirming: ""
    property int index: 0
    readonly property var actions: [
        {
            id: "lock",
            icon: "󰌾",
            label: "Lock",
            confirm: false
        },
        {
            id: "suspend",
            icon: "󰤄",
            label: "Suspend",
            confirm: false
        },
        {
            id: "logout",
            icon: "󰍃",
            label: "Log out",
            confirm: true
        },
        {
            id: "reboot",
            icon: "󰜉",
            label: "Reboot",
            confirm: true
        },
        {
            id: "poweroff",
            icon: "󰐥",
            label: "Shut down",
            confirm: true
        }
    ]
    function activate(a) {
        if (a.confirm && confirming !== a.id) {
            confirming = a.id;
            return;
        }
        if (a.id === "lock")
            return ShellState.lock(false);
        if (a.id === "suspend")
            return ShellState.lock(true);
        ShellState.close();
        if (a.id === "logout")
            Quickshell.execDetached([Qt.resolvedUrl("../scripts/shalec").toString().replace("file://", ""), "wm", "-q"]);
        else
            Quickshell.execDetached(["loginctl", a.id]);
    }
    focus: true
    Component.onCompleted: forceActiveFocus()
    Keys.onLeftPressed: index = (index + actions.length - 1) % actions.length
    Keys.onRightPressed: index = (index + 1) % actions.length
    Keys.onReturnPressed: activate(actions[index])
    Keys.onEnterPressed: activate(actions[index])

    PageHeader {
        Layout.fillWidth: true
        title: "Session"
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Repeater {
            model: root.actions
            Rectangle {
                id: button
                required property var modelData
                required property int index
                readonly property bool confirming: root.confirming === modelData.id
                readonly property bool focused: root.index === index
                Layout.fillWidth: true
                implicitHeight: 96
                radius: confirming ? Style.radiusLarge : Style.radius
                color: confirming ? Colors.red : focused || area.containsMouse ? Colors.container : Colors.surface
                Behavior on color {
                    CAnim {}
                }
                Behavior on radius {
                    Anim {}
                }
                scale: area.pressed ? 0.95 : 1
                Behavior on scale {
                    Anim {
                        duration: Style.durSmall
                        easing.bezierCurve: Style.spatialFast
                    }
                }
                ColumnLayout {
                    anchors.centerIn: parent
                    spacing: 6
                    Icon {
                        Layout.alignment: Qt.AlignHCenter
                        text: button.modelData.icon
                        size: 28
                        color: button.confirming ? Colors.background : button.modelData.id === "poweroff" ? Colors.red : Colors.accent
                    }
                    ShellText {
                        Layout.alignment: Qt.AlignHCenter
                        text: button.confirming ? "Confirm" : button.modelData.label
                        color: button.confirming ? Colors.background : Colors.foreground
                        font.pixelSize: Style.fontSmall + 1
                        font.weight: Font.Medium
                    }
                }
                MouseArea {
                    id: area
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onEntered: root.index = button.index
                    onClicked: root.activate(button.modelData)
                }
            }
        }
    }
    ShellText {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        text: root.confirming ? "Press again to confirm" : "← → choose   Enter select   Esc close"
        color: root.confirming ? Colors.red : Colors.muted
        font.pixelSize: Style.fontSmall
    }
}
