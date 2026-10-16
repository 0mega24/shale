pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Bluetooth
import "../components"
import ".."

ColumnLayout {
    id: root
    width: 400
    spacing: 10
    readonly property var adapter: Bluetooth.defaultAdapter
    readonly property var devices: (Bluetooth.devices?.values ?? []).slice().sort((a, b) => (b.connected - a.connected) || (b.paired - a.paired) || a.name.localeCompare(b.name))
    Component.onDestruction: {
        if (adapter)
            adapter.discovering = false;
    }
    function deviceIcon(d) {
        const i = d.icon || "";
        return i.includes("headset") || i.includes("headphone") ? "󰋋" : i.includes("audio") ? "󰓃" : i.includes("phone") ? "󰏲" : i.includes("mouse") ? "󰍽" : i.includes("keyboard") ? "󰌌" : i.includes("game") ? "󰊴" : "󰂯";
    }

    PageHeader {
        Layout.fillWidth: true
        title: "Bluetooth"
        back: "controls"
        IconButton {
            icon: "󰑐"
            checked: root.adapter?.discovering ?? false
            tooltip: "Scan for devices"
            enabled: root.adapter?.enabled ?? false
            onClicked: root.adapter.discovering = !root.adapter.discovering
        }
        IconButton {
            icon: "󰒓"
            tooltip: "Pair with Blueman"
            onClicked: {
                ShellState.close();
                Quickshell.execDetached(["blueman-manager"]);
            }
        }
    }
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 52
        radius: Style.radius
        color: Colors.surface
        SettingRow {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 12
            icon: "󰂯"
            label: root.adapter ? root.adapter.name || "Bluetooth" : "No adapter"
            checked: root.adapter?.enabled ?? false
            enabled: root.adapter !== null
            onToggled: root.adapter.enabled = !root.adapter.enabled
        }
    }
    ListView {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(340, Math.max(44, contentHeight))
        clip: true
        spacing: 2
        visible: root.adapter?.enabled ?? false
        model: root.devices
        boundsBehavior: Flickable.StopAtBounds
        delegate: ListRow {
            id: device
            required property var modelData
            width: ListView.view.width
            icon: root.deviceIcon(modelData)
            title: modelData.name || modelData.address
            subtitle: modelData.connected ? "Connected" + (modelData.batteryAvailable ? " · " + Math.round(modelData.battery * 100) + "%" : "") : modelData.paired ? "Paired" : "Available"
            active: modelData.connected
            onClicked: {
                if (modelData.connected)
                    modelData.disconnect();
                else if (modelData.paired)
                    modelData.connect();
                else
                    modelData.pair();
            }
            BusyDots {
                visible: device.modelData.state === BluetoothDeviceState.Connecting || device.modelData.pairing
            }
            IconButton {
                visible: device.modelData.paired && !device.modelData.connected
                implicitWidth: 30
                implicitHeight: 30
                icon: "󰆴"
                iconSize: 15
                tooltip: "Forget"
                onClicked: device.modelData.forget()
            }
        }
        ShellText {
            anchors.centerIn: parent
            visible: parent.count === 0
            text: "No devices"
            color: Colors.muted
        }
    }
    component BusyDots: ShellText {
        text: "…"
        color: Colors.accent
        font.weight: Font.Bold
    }
}
