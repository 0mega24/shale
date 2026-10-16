pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Wayland
import Quickshell.Widgets
import Quickshell.Bluetooth
import Quickshell.Services.UPower
import Quickshell.Services.SystemTray
import "../components"
import "../services"
import ".."

Item {
    id: root
    required property var screen
    implicitHeight: Style.barHeight

    readonly property var battery: UPower.displayDevice
    readonly property bool hasBattery: battery.isPresent && battery.isLaptopBattery !== false
    readonly property bool charging: battery.state === UPowerDeviceState.Charging || battery.state === UPowerDeviceState.FullyCharged
    readonly property int batteryPercent: Math.round(battery.percentage * 100)
    readonly property string batteryIcon: {
        const levels = charging ? ["󰢜", "󰂆", "󰂇", "󰂈", "󰢝", "󰂉", "󰢞", "󰂊", "󰂋", "󰂅"] : ["󰁺", "󰁻", "󰁼", "󰁽", "󰁾", "󰁿", "󰂀", "󰂁", "󰂂", "󰁹"];
        return levels[Math.max(0, Math.min(9, Math.floor(batteryPercent / 10)))];
    }
    readonly property var adapter: Bluetooth.defaultAdapter
    readonly property bool btConnected: (Bluetooth.devices?.values ?? []).some(d => d.connected)

    SystemClock {
        id: clock
        precision: SystemClock.Minutes
    }

    RowLayout {
        anchors.left: parent.left
        anchors.leftMargin: Math.max(8, Style.frame + 2)
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
        BarItem {
            screen: root.screen
            padding: 8
            onClicked: ShellState.openLauncher("launcher", root.screen)
            Icon {
                text: "󰣇"
                size: 20
                color: ShellState.launcher !== "" && ShellState.sameScreen(ShellState.activeScreen, root.screen) ? Colors.accent : Colors.foreground
            }
        }
        Workspaces {
            screenName: root.screen.name
        }
        BarItem {
            id: windowTitle
            screen: root.screen
            readonly property var toplevel: ToplevelManager.activeToplevel
            visible: toplevel !== null && (toplevel.title || "").length > 0 && root.width > 1000
            Layout.maximumWidth: Math.min(380, root.width / 4)
            onClicked: ShellState.openLauncher("windows", root.screen)
            IconImage {
                implicitSize: 18
                source: Quickshell.iconPath(DesktopEntries.heuristicLookup(windowTitle.toplevel?.appId ?? "")?.icon ?? "", true) || Quickshell.iconPath("application-x-executable", true)
            }
            ShellText {
                Layout.maximumWidth: windowTitle.Layout.maximumWidth - 50
                text: windowTitle.toplevel?.title ?? ""
                color: Colors.muted
            }
        }
    }

    RowLayout {
        anchors.centerIn: parent
        spacing: 6
        // Screen recording in progress: click to stop.
        BarItem {
            screen: root.screen
            visible: Recorder.recording
            pill: true
            padding: 12
            onClicked: Recorder.stop()
            Rectangle {
                implicitWidth: 10
                implicitHeight: 10
                radius: 5
                color: Colors.red
                SequentialAnimation on opacity {
                    running: Recorder.recording
                    loops: Animation.Infinite
                    NumberAnimation {
                        to: 0.3
                        duration: 700
                    }
                    NumberAnimation {
                        to: 1
                        duration: 700
                    }
                }
            }
            ShellText {
                text: Recorder.format(Recorder.elapsed)
                font.family: Style.monoFont
                font.weight: Font.DemiBold
            }
            Icon {
                name: "stop_circle"
                size: 17
                color: Colors.red
            }
        }
        BarItem {
            screen: root.screen
            popout: "dashboard"
            visible: Media.active !== null && Media.title.length > 0 && root.width > 1200
            onScrolled: delta => delta > 0 ? Media.active?.previous() : Media.active?.next()
            onRightClicked: Media.active?.togglePlaying()
            Icon {
                text: Media.playing ? "󰏤" : "󰐊"
                size: 17
                color: Colors.accent
            }
            ShellText {
                Layout.maximumWidth: 220
                text: Media.title + (Media.artist ? " · " + Media.artist : "")
                color: Colors.muted
            }
        }
        BarItem {
            screen: root.screen
            popout: "dashboard"
            pill: true
            padding: 14
            onClicked: ShellState.dashTab = 0
            ShellText {
                text: Qt.formatDateTime(clock.date, Settings.use24Hour ? "HH:mm" : "h:mm AP")
                font.weight: Font.Bold
                font.pixelSize: Style.fontNormal + 1
            }
            ShellText {
                text: Qt.formatDateTime(clock.date, "ddd d MMM")
                color: Colors.muted
            }
        }
    }

    RowLayout {
        anchors.right: parent.right
        anchors.rightMargin: Math.max(8, Style.frame + 2)
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        BarItem {
            screen: root.screen
            popout: "dashboard"
            visible: Settings.showStats && root.width > 1100
            onClicked: ShellState.dashTab = 1
            Component.onCompleted: SystemStats.users++
            Component.onDestruction: SystemStats.users--
            Icon {
                text: "󰍛"
                size: 17
                color: Colors.accent
            }
            ShellText {
                text: Math.round(SystemStats.cpu) + "%"
                font.family: Style.monoFont
                font.pixelSize: Style.fontSmall + 1
            }
            Icon {
                text: "󰘚"
                size: 17
                color: Colors.accent
            }
            ShellText {
                text: SystemStats.memUsed.toFixed(1) + "G"
                font.family: Style.monoFont
                font.pixelSize: Style.fontSmall + 1
            }
        }
        Rectangle {
            visible: SystemTray.items.values.length > 0 && root.width > 800
            implicitHeight: 30
            implicitWidth: trayRow.implicitWidth + 12
            radius: height / 2
            color: Colors.surface
            Row {
                id: trayRow
                anchors.centerIn: parent
                spacing: 2
                Repeater {
                    model: SystemTray.items
                    BarItem {
                        id: trayEntry
                        required property var modelData
                        screen: root.screen
                        padding: 4
                        implicitHeight: 26
                        onClicked: modelData.onlyMenu && modelData.hasMenu ? openMenu() : modelData.activate()
                        onRightClicked: openMenu()
                        onScrolled: delta => modelData.scroll(delta, false)
                        function openMenu() {
                            if (!modelData.hasMenu)
                                return;
                            ShellState.trayItem = modelData;
                            ShellState.open("tray", root.screen, centerX());
                        }
                        IconImage {
                            implicitSize: 18
                            source: trayEntry.modelData.icon
                        }
                    }
                }
            }
        }
        BarItem {
            screen: root.screen
            popout: "controls"
            pill: true
            padding: 12
            onScrolled: delta => Audio.setVolume(Audio.volume + (delta > 0 ? 5 : -5))
            Icon {
                text: Network.icon
                size: 17
            }
            Icon {
                visible: root.adapter !== null
                text: !root.adapter?.enabled ? "󰂲" : root.btConnected ? "󰂱" : "󰂯"
                size: 17
                color: root.adapter?.enabled ? Colors.foreground : Colors.muted
            }
            Icon {
                text: Audio.icon
                size: 17
            }
            Icon {
                visible: Audio.micMuted
                text: "󰍭"
                size: 17
                color: Colors.red
            }
            Icon {
                visible: ShellState.caffeine
                text: "󰅶"
                size: 17
                color: Colors.accent
            }
            BatteryIcon {
                visible: root.hasBattery
                level: root.batteryPercent / 100
                charging: root.charging
            }
            ShellText {
                visible: root.hasBattery
                text: root.batteryPercent + "%"
                font.pixelSize: Style.fontSmall + 1
                font.weight: Font.Medium
            }
        }
        BarItem {
            screen: root.screen
            popout: "notifications"
            padding: 8
            Icon {
                text: Settings.doNotDisturb ? "󰂛" : Notifs.count > 0 ? "󰂞" : "󰂚"
                size: 18
                color: Notifs.count > 0 && !Settings.doNotDisturb ? Colors.accent : Colors.foreground
            }
        }
        BarItem {
            screen: root.screen
            popout: "session"
            padding: 8
            Icon {
                text: "󰐥"
                size: 18
                color: Colors.red
            }
        }
    }
}
