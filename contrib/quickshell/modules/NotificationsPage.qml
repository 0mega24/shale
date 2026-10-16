pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "../components"
import "../services"
import ".."

ColumnLayout {
    id: root
    width: 420
    spacing: 10
    PageHeader {
        Layout.fillWidth: true
        title: "Notifications"
        IconButton {
            icon: Settings.doNotDisturb ? "󰂛" : "󰂚"
            checked: Settings.doNotDisturb
            tooltip: "Do not disturb"
            onClicked: Settings.doNotDisturb = !Settings.doNotDisturb
        }
        IconButton {
            icon: "󰎟"
            tooltip: "Clear all"
            enabled: Notifs.count > 0
            onClicked: Notifs.clear()
        }
    }
    ListView {
        id: list
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(520, Math.max(160, contentHeight))
        clip: true
        spacing: 8
        model: Notifs.history
        boundsBehavior: Flickable.StopAtBounds
        add: Transition {
            Anim {
                property: "opacity"
                from: 0
                to: 1
            }
        }
        removeDisplaced: Transition {
            Anim {
                property: "y"
            }
        }
        delegate: NotificationCard {
            required property var modelData
            width: ListView.view.width
            notification: Notifs.lookup(modelData.id) || modelData
            onDismissed: Notifs.remove(modelData.id)
        }
        ColumnLayout {
            anchors.centerIn: parent
            visible: list.count === 0
            spacing: 6
            Icon {
                Layout.alignment: Qt.AlignHCenter
                text: "󰂜"
                size: 44
                color: Colors.muted
            }
            ShellText {
                Layout.alignment: Qt.AlignHCenter
                text: "All caught up"
                color: Colors.muted
            }
        }
    }
}
