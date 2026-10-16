import QtQuick
import QtQuick.Shapes
import ".."

Item {
    id: root
    property real value: 0
    property string icon
    property string label
    property string caption
    property real thickness: 8
    implicitWidth: 92
    implicitHeight: 92
    property real shown: value
    Behavior on shown {
        Anim {
            duration: Style.durLarge
        }
    }
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: "transparent"
            strokeColor: Colors.raised
            strokeWidth: root.thickness
            capStyle: ShapePath.RoundCap
            PathAngleArc {
                centerX: root.width / 2
                centerY: root.height / 2
                radiusX: root.width / 2 - root.thickness / 2
                radiusY: radiusX
                startAngle: 135
                sweepAngle: 270
            }
        }
        ShapePath {
            fillColor: "transparent"
            strokeColor: Colors.accent
            strokeWidth: root.thickness
            capStyle: ShapePath.RoundCap
            PathAngleArc {
                centerX: root.width / 2
                centerY: root.height / 2
                radiusX: root.width / 2 - root.thickness / 2
                radiusY: radiusX
                startAngle: 135
                sweepAngle: Math.max(0.1, 270 * Math.min(1, root.shown))
            }
        }
    }
    Column {
        anchors.centerIn: parent
        spacing: 0
        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.icon
            size: 18
            color: Colors.accent
        }
        ShellText {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.label
            font.pixelSize: Style.fontNormal
            font.weight: Font.DemiBold
        }
    }
    ShellText {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: -2
        text: root.caption
        color: Colors.muted
        font.pixelSize: Style.fontSmall
    }
}
