import QtQuick
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    property string icon
    property string title
    property string subtitle
    property bool active: false
    property bool highlighted: false
    default property alias trailing: trail.data
    readonly property alias hovered: layer.containsMouse
    signal clicked
    implicitHeight: subtitle ? 54 : 44
    implicitWidth: 300
    radius: Style.radius
    color: active ? Colors.container : highlighted ? Colors.raised : "transparent"
    Behavior on color {
        CAnim {}
    }
    StateLayer {
        id: layer
        onClicked: root.clicked()
    }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 8
        spacing: 12
        Icon {
            visible: root.icon.length > 0
            text: root.icon
            size: 20
            color: root.active ? Colors.accent : Colors.foreground
            Layout.preferredWidth: 24
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 1
            ShellText {
                Layout.fillWidth: true
                text: root.title
                font.weight: root.active ? Font.DemiBold : Font.Normal
            }
            ShellText {
                Layout.fillWidth: true
                visible: text.length > 0
                text: root.subtitle
                color: Colors.muted
                font.pixelSize: Style.fontSmall
            }
        }
        RowLayout {
            id: trail
            spacing: 4
        }
    }
}
