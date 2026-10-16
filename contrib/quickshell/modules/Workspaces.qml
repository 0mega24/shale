pragma ComponentBehavior: Bound
import QtQuick
import "../components"
import "../services"
import ".."

Rectangle {
    id: root
    required property string screenName
    readonly property var desktops: Shale.desktopsFor(screenName)
    readonly property int activeIndex: desktops.findIndex(d => d.letter === d.letter.toLowerCase())
    readonly property int cell: 26
    implicitWidth: row.implicitWidth + 8
    implicitHeight: 30
    radius: height / 2
    color: Colors.surface

    property real target: Math.max(0, activeIndex) * cell
    property real lead: target
    property real trail: target
    property bool forward: true
    onTargetChanged: forward = target >= Math.min(lead, trail)
    Behavior on lead {
        Anim {
            duration: root.forward ? Style.durSmall + 60 : Style.dur + 100
        }
    }
    Behavior on trail {
        Anim {
            duration: root.forward ? Style.dur + 100 : Style.durSmall + 60
        }
    }
    Rectangle {
        visible: root.activeIndex >= 0
        x: 4 + Math.min(root.lead, root.trail)
        width: Math.abs(root.lead - root.trail) + root.cell
        height: root.cell
        anchors.verticalCenter: parent.verticalCenter
        radius: height / 2
        color: Colors.accent
    }
    Row {
        id: row
        x: 4
        anchors.verticalCenter: parent.verticalCenter
        Repeater {
            model: root.desktops
            Item {
                id: cellItem
                required property var modelData
                required property int index
                readonly property bool active: index === root.activeIndex
                readonly property bool occupied: modelData.letter.toLowerCase() === "o"
                readonly property bool urgent: modelData.letter.toLowerCase() === "u"
                width: root.cell
                height: root.cell
                Rectangle {
                    anchors.centerIn: parent
                    width: root.cell - 2
                    height: root.cell - 2
                    radius: width / 2
                    color: Colors.foreground
                    opacity: cellArea.containsMouse && !cellItem.active ? (cellArea.pressed ? 0.2 : 0.1) : 0
                    Behavior on opacity {
                        NumberAnimation {
                            duration: Style.durSmall
                        }
                    }
                }
                ShellText {
                    anchors.centerIn: parent
                    visible: cellItem.active || cellItem.occupied || cellItem.urgent
                    text: cellItem.modelData.name
                    font.pixelSize: Style.fontSmall + 1
                    font.weight: Font.DemiBold
                    color: cellItem.active ? Colors.onAccent : cellItem.urgent ? Colors.red : Colors.foreground
                    Behavior on color {
                        CAnim {}
                    }
                }
                Rectangle {
                    anchors.centerIn: parent
                    visible: !cellItem.active && !cellItem.occupied && !cellItem.urgent
                    width: cellArea.containsMouse ? 8 : 5
                    height: width
                    radius: width / 2
                    Behavior on width {
                        Anim {
                            duration: Style.durSmall
                            easing.bezierCurve: Style.spatialFast
                        }
                    }
                    color: Colors.muted
                    opacity: 0.6
                }
                MouseArea {
                    id: cellArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: Shale.focus(root.screenName, cellItem.modelData.name)
                }
            }
        }
    }
    WheelHandler {
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: e => {
            const next = root.activeIndex + (e.angleDelta.y < 0 ? 1 : -1);
            if (next >= 0 && next < root.desktops.length)
                Shale.focus(root.screenName, root.desktops[next].name);
        }
    }
}
