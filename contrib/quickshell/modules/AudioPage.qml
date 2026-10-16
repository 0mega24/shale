pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Quickshell.Services.Pipewire
import "../components"
import "../services"
import ".."

ColumnLayout {
    id: root
    width: 420
    spacing: 10

    component Section: ShellText {
        Layout.topMargin: 6
        Layout.leftMargin: 4
        color: Colors.muted
        font.pixelSize: Style.fontSmall
        font.weight: Font.DemiBold
    }

    PageHeader {
        Layout.fillWidth: true
        title: "Sound"
        back: "controls"
    }
    Section {
        text: "Output"
    }
    LevelSlider {
        Layout.fillWidth: true
        icon: Audio.icon
        value: Audio.volume / 100
        muted: Audio.muted
        onMoved: v => Audio.setVolume(v * 100)
        onIconClicked: Audio.toggleMute()
    }
    Repeater {
        model: Audio.sinks
        ListRow {
            required property var modelData
            Layout.fillWidth: true
            icon: modelData.description?.toLowerCase().includes("hdmi") ? "󰡁" : modelData.description?.toLowerCase().includes("head") ? "󰋋" : "󰓃"
            title: modelData.description || modelData.name
            active: Audio.sink === modelData
            onClicked: Pipewire.preferredDefaultAudioSink = modelData
        }
    }
    Section {
        text: "Input"
    }
    LevelSlider {
        Layout.fillWidth: true
        icon: Audio.micMuted ? "󰍭" : "󰍬"
        value: Audio.micVolume / 100
        muted: Audio.micMuted
        enabled: Audio.source !== null
        onMoved: v => Audio.setMicVolume(v * 100)
        onIconClicked: Audio.toggleMic()
    }
    Repeater {
        model: Audio.sources
        ListRow {
            required property var modelData
            Layout.fillWidth: true
            icon: "󰍬"
            title: modelData.description || modelData.name
            active: Audio.source === modelData
            onClicked: Pipewire.preferredDefaultAudioSource = modelData
        }
    }
    Section {
        text: "Applications"
        visible: apps.count > 0
    }
    Repeater {
        id: apps
        model: Pipewire.nodes.values.filter(n => n.audio !== null && n.isStream && n.isSink)
        RowLayout {
            id: app
            required property var modelData
            Layout.fillWidth: true
            spacing: 10
            PwObjectTracker {
                objects: [app.modelData]
            }
            ShellText {
                Layout.preferredWidth: 110
                text: app.modelData.properties["application.name"] || app.modelData.name
                color: Colors.muted
            }
            LevelSlider {
                Layout.fillWidth: true
                implicitHeight: 32
                icon: app.modelData.audio?.muted ? "󰝟" : "󰕾"
                value: app.modelData.audio?.volume ?? 0
                muted: app.modelData.audio?.muted ?? false
                onMoved: v => app.modelData.audio.volume = v
                onIconClicked: app.modelData.audio.muted = !app.modelData.audio.muted
            }
        }
    }
}
