import QtQuick
import ".."

Item {
    id: root
    property real level: 1          // 0..1
    property bool charging: false
    property color color: Colors.foreground
    readonly property bool low: level <= 0.15 && !charging
    readonly property color tint: low ? Colors.red : charging ? Colors.green : color
    implicitWidth: 24
    implicitHeight: 13
    Rectangle {
        id: body
        width: parent.width - 3
        height: parent.height
        radius: 4
        color: "transparent"
        border.width: 1.5
        border.color: Colors.alpha(root.tint, 0.55)
        Rectangle {
            x: 2.5
            y: 2.5
            height: parent.height - 5
            width: Math.max(2, (parent.width - 5) * Math.min(1, root.level))
            radius: 2
            color: root.tint
            Behavior on width {
                Anim {}
            }
        }
    }
    Rectangle {
        anchors.verticalCenter: body.verticalCenter
        anchors.left: body.right
        anchors.leftMargin: 1
        width: 2
        height: 5
        radius: 1
        color: Colors.alpha(root.tint, 0.55)
    }
    Icon {
        visible: root.charging
        anchors.centerIn: body
        name: "bolt"
        size: 12
        color: Colors.background
    }
}
