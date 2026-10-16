import QtQuick
import ".."

Rectangle {
    id: root
    property string icon
    property real iconSize: 18
    property bool checked: false
    property bool tonal: false
    property string tooltip: ""
    property color iconColor: checked ? Colors.onAccent : Colors.foreground
    readonly property alias hovered: layer.containsMouse
    signal clicked
    signal rightClicked
    implicitWidth: 36
    implicitHeight: 36
    radius: checked ? Style.radius : height / 2
    color: checked ? Colors.accent : tonal ? Colors.raised : "transparent"
    Behavior on color {
        CAnim {}
    }
    Behavior on radius {
        Anim {
            duration: Style.durSmall
        }
    }
    Icon {
        anchors.centerIn: parent
        text: root.icon
        size: root.iconSize
        color: root.enabled ? root.iconColor : Colors.muted
        scale: layer.pressed ? 0.85 : 1
        Behavior on scale {
            Anim {
                duration: Style.durSmall
                easing.bezierCurve: Style.spatialFast
            }
        }
    }
    StateLayer {
        id: layer
        tint: root.checked ? Colors.onAccent : Colors.foreground
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: e => e.button === Qt.RightButton ? root.rightClicked() : root.clicked()
    }
    Tooltip {
        target: layer
        text: root.tooltip
    }
}
