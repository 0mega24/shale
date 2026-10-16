pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Quickshell
import "../components"
import "../services"
import ".."

ColumnLayout {
    id: root
    width: 400
    spacing: 10
    property var selected: null
    Component.onCompleted: {
        if (Network.status.wifi)
            Network.run({
                action: "scan"
            });
    }

    PageHeader {
        Layout.fillWidth: true
        title: "Network"
        back: "controls"
        IconButton {
            icon: "󰑐"
            tooltip: "Scan"
            enabled: !Network.busy && Network.status.wifi === true
            onClicked: Network.run({
                action: "scan"
            })
            RotationAnimation on rotation {
                running: Network.busy
                loops: Animation.Infinite
                from: 0
                to: 360
                duration: 900
            }
        }
        IconButton {
            icon: "󰒓"
            tooltip: "Advanced (nmtui)"
            onClicked: {
                ShellState.close();
                Quickshell.execDetached([Settings.terminal, "-e", "nmtui"]);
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
            icon: "󰖩"
            label: "Wi-Fi"
            checked: Network.status.wifi ?? false
            enabled: Network.status.hasWifi === true && !Network.busy
            onToggled: Network.run({
                action: "radio",
                enabled: !Network.status.wifi
            })
        }
    }
    ShellText {
        visible: !Network.status.available
        text: Network.status.error || "NetworkManager unavailable"
        color: Colors.red
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
    }
    Repeater {
        model: Network.connections
        ListRow {
            id: connection
            required property var modelData
            Layout.fillWidth: true
            active: true
            icon: modelData.type === "802-3-ethernet" ? "󰈀" : Network.icon
            title: modelData.name
            subtitle: "Connected"
            ActionButton {
                style: "text"
                text: "Disconnect"
                enabled: !Network.busy
                onClicked: Network.run({
                    action: "disconnect",
                    path: connection.modelData.path
                })
            }
        }
    }
    ShellText {
        Layout.topMargin: 4
        Layout.leftMargin: 4
        text: Network.busy ? "Working…" : "Available networks"
        color: Colors.muted
        font.pixelSize: Style.fontSmall
        font.weight: Font.DemiBold
    }
    ListView {
        id: list
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(300, Math.max(44, contentHeight))
        clip: true
        spacing: 2
        model: (Network.status.networks ?? []).filter(n => !n.active).sort((a, b) => b.strength - a.strength)
        boundsBehavior: Flickable.StopAtBounds
        delegate: ColumnLayout {
            id: net
            required property var modelData
            width: ListView.view.width
            spacing: 6
            readonly property bool open: root.selected?.path === modelData.path
            ListRow {
                Layout.fillWidth: true
                icon: Network.strengthIcon(net.modelData.strength)
                title: net.modelData.ssid
                subtitle: net.modelData.security === "open" ? "Open" : "Secured"
                highlighted: net.open
                onClicked: {
                    root.selected = net.open ? null : net.modelData;
                    if (!root.selected)
                        return;
                    if (net.modelData.security === "open")
                        root.connect("");
                }
                Icon {
                    visible: net.modelData.security !== "open"
                    text: "󰌾"
                    size: 14
                    color: Colors.muted
                }
            }
            RowLayout {
                visible: net.open && net.modelData.security !== "open"
                Layout.fillWidth: true
                Layout.leftMargin: 8
                Layout.rightMargin: 8
                Layout.bottomMargin: 6
                Field {
                    id: password
                    Layout.fillWidth: true
                    icon: "󰟵"
                    placeholderText: "Password (blank if saved)"
                    echoMode: TextInput.Password
                    onVisibleChanged: if (visible) forceActiveFocus()
                    onAccepted: root.connect(text)
                }
                IconButton {
                    icon: "󰁔"
                    checked: true
                    onClicked: root.connect(password.text)
                }
            }
        }
    }
    function connect(password) {
        Network.run({
            action: "connect",
            network: selected,
            password
        });
        selected = null;
    }
    ShellText {
        text: Network.error
        visible: text.length > 0
        color: Colors.red
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
    }
}
