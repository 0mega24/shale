import QtQuick
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    property string icon
    property string label
    property string sublabel
    property bool active: false
    property bool hasPage: false
    signal toggled
    signal openPage
    implicitHeight: 58
    implicitWidth: 170
    radius: active ? Style.radiusLarge : Style.radius
    color: active ? Colors.accent : Colors.raised
    Behavior on color {
        CAnim {}
    }
    Behavior on radius {
        Anim {
            duration: Style.durSmall
        }
    }
    readonly property color fg: active ? Colors.onAccent : Colors.foreground
    StateLayer {
        tint: root.fg
        onClicked: root.toggled()
    }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: root.hasPage ? 4 : 14
        spacing: 10
        Icon {
            text: root.icon
            size: 20
            color: root.fg
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            ShellText {
                Layout.fillWidth: true
                text: root.label
                color: root.fg
                font.weight: Font.DemiBold
            }
            ShellText {
                Layout.fillWidth: true
                visible: text.length > 0
                text: root.sublabel
                color: root.fg
                opacity: 0.75
                font.pixelSize: Style.fontSmall
            }
        }
        IconButton {
            visible: root.hasPage
            icon: "󰅂"
            iconSize: 16
            implicitWidth: 30
            implicitHeight: 30
            iconColor: root.fg
            onClicked: root.openPage()
        }
    }
}
