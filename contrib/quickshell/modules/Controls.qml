pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Io
import Quickshell.Widgets
import Quickshell.Bluetooth
import "../components"
import "../services"
import ".."

ColumnLayout {
    id: root
    width: 400
    spacing: 14
    readonly property var adapter: Bluetooth.defaultAdapter
    readonly property var btDevice: (Bluetooth.devices?.values ?? []).find(d => d.connected) ?? null
    Component.onCompleted: SystemStats.users++
    Component.onDestruction: SystemStats.users--

    Process {
        id: host
        running: true
        command: ["cat", "/etc/hostname"]
        stdout: StdioCollector {
            id: hostOut
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        ClippingRectangle {
            implicitWidth: 44
            implicitHeight: 44
            radius: 22
            color: Colors.container
            ShellText {
                anchors.centerIn: parent
                visible: face.status !== Image.Ready
                text: (Quickshell.env("USER") || "?").charAt(0).toUpperCase()
                color: Colors.accent
                font.pixelSize: 20
                font.weight: Font.Bold
            }
            Image {
                id: face
                anchors.fill: parent
                source: "file://" + Quickshell.env("HOME") + "/.face"
                fillMode: Image.PreserveAspectCrop
                sourceSize.width: 88
                sourceSize.height: 88
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            ShellText {
                text: Quickshell.env("USER") + "@" + (hostOut.text.trim() || "localhost")
                font.weight: Font.DemiBold
                Layout.fillWidth: true
            }
            ShellText {
                text: "Up " + SystemStats.formatUptime()
                color: Colors.muted
                font.pixelSize: Style.fontSmall
            }
        }
        IconButton {
            icon: "󰏘"
            tonal: true
            tooltip: "Appearance"
            onClicked: ShellState.page = "appearance"
        }
        IconButton {
            icon: "󰌾"
            tonal: true
            tooltip: "Lock"
            onClicked: ShellState.lock(false)
        }
        IconButton {
            icon: "󰐥"
            tonal: true
            tooltip: "Session"
            onClicked: ShellState.page = "session"
        }
    }

    GridLayout {
        Layout.fillWidth: true
        columns: 2
        rowSpacing: 8
        columnSpacing: 8
        ToggleTile {
            Layout.fillWidth: true
            icon: Network.wired ? "󰈀" : Network.status.wifi ? Network.icon : "󰤮"
            label: Network.wired ? "Ethernet" : "Wi-Fi"
            sublabel: Network.label
            active: Network.wired || (Network.status.wifi ?? false)
            hasPage: true
            onToggled: Network.run({
                action: "radio",
                enabled: !Network.status.wifi
            })
            onOpenPage: ShellState.page = "network"
        }
        ToggleTile {
            Layout.fillWidth: true
            icon: root.adapter?.enabled ? (root.btDevice ? "󰂱" : "󰂯") : "󰂲"
            label: "Bluetooth"
            sublabel: !root.adapter ? "Unavailable" : !root.adapter.enabled ? "Off" : root.btDevice ? root.btDevice.name : "On"
            active: root.adapter?.enabled ?? false
            hasPage: true
            onToggled: {
                if (root.adapter)
                    root.adapter.enabled = !root.adapter.enabled;
            }
            onOpenPage: ShellState.page = "bluetooth"
        }
        ToggleTile {
            Layout.fillWidth: true
            icon: Settings.doNotDisturb ? "󰂛" : "󰂚"
            label: "Do not disturb"
            sublabel: Settings.doNotDisturb ? "On" : "Off"
            active: Settings.doNotDisturb
            onToggled: Settings.doNotDisturb = !Settings.doNotDisturb
        }
        ToggleTile {
            Layout.fillWidth: true
            icon: Audio.micMuted ? "󰍭" : "󰍬"
            label: "Microphone"
            sublabel: Audio.source ? (Audio.micMuted ? "Muted" : Audio.micVolume + "%") : "None"
            active: Audio.source !== null && !Audio.micMuted
            onToggled: Audio.toggleMic()
        }
        ToggleTile {
            Layout.fillWidth: true
            icon: "󰅶"
            label: "Keep awake"
            sublabel: ShellState.caffeine ? "Idle inhibited" : "Off"
            active: ShellState.caffeine
            onToggled: ShellState.caffeine = !ShellState.caffeine
        }
        ToggleTile {
            Layout.fillWidth: true
            icon: Colors.light ? "󰖨" : "󰖔"
            label: Colors.light ? "Light mode" : "Dark mode"
            sublabel: Settings.theme.replace("-", " ")
            active: !Colors.light
            onToggled: {
                const pairs = {
                    "dynamic": "dynamic-light",
                    "dynamic-light": "dynamic",
                    "dusk": "dawn",
                    "dawn": "dusk",
                    "ocean": "dawn"
                };
                Settings.theme = pairs[Settings.theme] ?? "dynamic";
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            LevelSlider {
                Layout.fillWidth: true
                icon: Audio.icon
                value: Audio.volume / 100
                muted: Audio.muted
                onMoved: v => Audio.setVolume(v * 100)
                onIconClicked: Audio.toggleMute()
            }
            IconButton {
                icon: "󰅂"
                tonal: true
                tooltip: "Sound settings"
                onClicked: ShellState.page = "audio"
            }
        }
        LevelSlider {
            Layout.fillWidth: true
            Layout.rightMargin: 42
            visible: Brightness.available
            icon: "󰃠"
            value: Brightness.percent / 100
            onMoved: v => Brightness.setPercent(v * 100)
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        ActionButton {
            Layout.fillWidth: true
            icon: "󰹑"
            text: "Screenshot"
            onClicked: ShellState.screenshot("region")
        }
        ActionButton {
            Layout.fillWidth: true
            icon: "󰕰"
            text: "Wallpaper"
            onClicked: ShellState.page = "appearance"
        }
    }
}
