import QtQuick
import QtQuick.Layouts
import "../components"
import ".."

Item {
    id: root
    implicitWidth: 60
    implicitHeight: 236
    readonly property string icon: {
        if (ShellState.osd === "brightness")
            return ShellState.osdValue < 0.34 ? "󰃞" : ShellState.osdValue < 0.67 ? "󰃟" : "󰃠";
        if (ShellState.osd === "mic")
            return ShellState.osdMuted ? "󰍭" : "󰍬";
        return ShellState.osdMuted || ShellState.osdValue === 0 ? "󰝟" : ShellState.osdValue < 0.34 ? "󰕿" : ShellState.osdValue < 0.67 ? "󰖀" : "󰕾";
    }
    property real shown: ShellState.osdValue
    Behavior on shown {
        Anim {
            duration: Style.durSmall
            easing.bezierCurve: Style.standard
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10
        Rectangle {
            Layout.fillHeight: true
            Layout.alignment: Qt.AlignHCenter
            implicitWidth: 36
            radius: width / 2
            color: Colors.raised
            clip: true
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: Math.max(width, parent.height * Math.min(1, root.shown))
                radius: width / 2
                color: ShellState.osdMuted ? Colors.muted : Colors.accent
                Behavior on color {
                    CAnim {}
                }
            }
            Icon {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                text: root.icon
                size: 18
                color: Colors.onAccent
            }
        }
        ShellText {
            Layout.alignment: Qt.AlignHCenter
            text: Math.round(root.shown * 100)
            font.weight: Font.DemiBold
            font.pixelSize: Style.fontSmall + 1
        }
    }
}
