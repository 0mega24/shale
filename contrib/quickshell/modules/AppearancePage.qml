pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Qt.labs.folderlistmodel
import Quickshell.Widgets
import "../components"
import ".."

ColumnLayout {
    id: root
    width: 660
    spacing: 12

    component Section: ShellText {
        Layout.topMargin: 4
        Layout.leftMargin: 4
        color: Colors.muted
        font.pixelSize: Style.fontSmall
        font.weight: Font.DemiBold
    }

    PageHeader {
        Layout.fillWidth: true
        title: "Appearance"
        back: "controls"
    }

    Section {
        text: "Theme"
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Repeater {
            model: [
                {
                    id: "dynamic",
                    name: "Wallpaper"
                },
                {
                    id: "dynamic-light",
                    name: "Wallpaper light"
                },
                {
                    id: "dusk",
                    name: "Dusk"
                },
                {
                    id: "dawn",
                    name: "Dawn"
                },
                {
                    id: "ocean",
                    name: "Ocean"
                }
            ]
            Rectangle {
                id: chip
                required property var modelData
                readonly property bool selected: Settings.theme === modelData.id
                readonly property var preview: {
                    const seed = Colors.seed;
                    if (modelData.id === "dynamic")
                        return [Qt.hsla(seed.hslHue, 0.2, 0.09, 1), Qt.hsla(seed.hslHue, Math.max(0.45, seed.hslSaturation), 0.78, 1)];
                    if (modelData.id === "dynamic-light")
                        return [Qt.hsla(seed.hslHue, 0.3, 0.95, 1), Qt.hsla(seed.hslHue, Math.max(0.45, seed.hslSaturation), 0.4, 1)];
                    const p = Colors.palettes[modelData.id];
                    return [p.background, p.accent];
                }
                Layout.fillWidth: true
                implicitHeight: 74
                radius: Style.radius
                color: chip.preview[0]
                border.width: selected ? 3 : 1
                border.color: selected ? Colors.accent : Colors.border
                Behavior on border.width {
                    Anim {
                        duration: Style.durSmall
                    }
                }
                Rectangle {
                    x: 12
                    y: 12
                    width: 22
                    height: 22
                    radius: 11
                    color: chip.preview[1]
                }
                Icon {
                    visible: chip.selected
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 10
                    text: "󰄬"
                    size: 16
                    color: chip.preview[1]
                }
                Text {
                    x: 12
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 10
                    text: chip.modelData.name
                    color: chip.preview[1]
                    font.family: Style.font
                    font.pixelSize: Style.fontSmall + 1
                    font.weight: Font.DemiBold
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: Settings.theme = chip.modelData.id
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Section {
            text: "Wallpaper"
            Layout.fillWidth: true
        }
        Field {
            id: folder
            Layout.preferredWidth: 330
            implicitHeight: 34
            icon: "󰉋"
            font.pixelSize: Style.fontSmall + 1
            text: Settings.wallpaperDirectory
            placeholderText: "Wallpaper folder · Enter"
            onAccepted: Settings.wallpaperDirectory = text
        }
    }
    FolderListModel {
        id: images
        folder: "file://" + Settings.wallpaperDirectory
        nameFilters: ["*.png", "*.jpg", "*.jpeg", "*.webp", "*.avif", "*.PNG", "*.JPG"]
        showDirs: false
    }
    GridView {
        id: grid
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(2, Math.ceil(count / 4)) * cellHeight || 60
        clip: true
        cellWidth: width / 4
        cellHeight: cellWidth * 0.62
        model: images
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }
        delegate: Item {
            id: tile
            required property string filePath
            required property url fileUrl
            width: grid.cellWidth
            height: grid.cellHeight
            readonly property bool current: Settings.wallpaper === filePath
            ClippingRectangle {
                anchors.fill: parent
                anchors.margins: 4
                radius: tile.current ? Style.radiusLarge : Style.radiusSmall
                color: Colors.raised
                border.width: tile.current ? 3 : 0
                border.color: Colors.accent
                Behavior on radius {
                    Anim {
                        duration: Style.durSmall
                    }
                }
                Image {
                    anchors.fill: parent
                    source: tile.fileUrl
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    sourceSize.width: 240
                    sourceSize.height: 150
                    scale: hover.hovered ? 1.06 : 1
                    Behavior on scale {
                        Anim {}
                    }
                }
                HoverHandler {
                    id: hover
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: Settings.wallpaper = tile.filePath
                }
            }
        }
        ShellText {
            anchors.centerIn: parent
            visible: images.count === 0
            text: "No images in this folder"
            color: Colors.muted
        }
    }

    Section {
        text: "Shell"
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        Icon {
            text: "󰂵"
            size: 18
            color: Colors.muted
        }
        ShellText {
            text: "Panel opacity"
        }
        LevelSlider {
            Layout.fillWidth: true
            implicitHeight: 32
            icon: ""
            value: (Settings.panelOpacity - 0.3) / 0.7
            onMoved: v => Settings.panelOpacity = Math.round((0.3 + v * 0.7) * 100) / 100
        }
    }
    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: 24
        rowSpacing: 10
        SettingRow {
            Layout.fillWidth: true
            icon: "󰹞"
            label: "Screen frame"
            checked: Settings.frame
            onToggled: Settings.frame = !Settings.frame
        }
        SettingRow {
            Layout.fillWidth: true
            icon: "󰘷"
            label: "Shadows"
            checked: Settings.shadows
            onToggled: Settings.shadows = !Settings.shadows
        }
        SettingRow {
            Layout.fillWidth: true
            icon: "󰥔"
            label: "24-hour clock"
            checked: Settings.use24Hour
            onToggled: Settings.use24Hour = !Settings.use24Hour
        }
        SettingRow {
            Layout.fillWidth: true
            icon: "󰍛"
            label: "Stats in bar"
            checked: Settings.showStats
            onToggled: Settings.showStats = !Settings.showStats
        }
        SettingRow {
            Layout.fillWidth: true
            icon: "󰌾"
            label: "Auto lock"
            sublabel: "After " + Math.round(Settings.lockTimeout / 60) + " min idle"
            checked: Settings.idleLock
            onToggled: Settings.idleLock = !Settings.idleLock
        }
    }
}
