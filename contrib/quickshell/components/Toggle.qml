import QtQuick
import ".."

Rectangle {
    id: root
    property bool checked
    signal toggled
    implicitWidth: 48
    implicitHeight: 28
    radius: height / 2
    color: checked ? Colors.accent : Colors.raised
    border.width: checked ? 0 : 2
    border.color: Colors.muted
    Behavior on color {
        CAnim {}
    }
    Rectangle {
        property real knob: root.checked ? 20 : area.pressed ? 22 : 14
        width: knob
        height: knob
        radius: knob / 2
        anchors.verticalCenter: parent.verticalCenter
        x: root.checked ? root.width - width - 4 : (root.height - height) / 2 + 1
        color: root.checked ? Colors.onAccent : Colors.muted
        Behavior on x {
            Anim {
                duration: Style.dur
                easing.bezierCurve: Style.spatial
            }
        }
        Behavior on knob {
            Anim {
                duration: Style.durSmall
            }
        }
        Behavior on color {
            CAnim {}
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: root.toggled()
    }
}
