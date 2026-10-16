import QtQuick
import QtQuick.Layouts
import ".."

Rectangle {
    id: root
    property string text
    property string icon
    property string style: "tonal"
    property bool selected: false
    property string tooltip: ""
    property real fontSize: Style.fontNormal
    property alias horizontalAlignment: row.alignment
    readonly property bool filled: style === "filled" || selected
    readonly property color contentColor: !enabled ? Colors.muted : filled ? Colors.onAccent : style === "text" ? Colors.accent : Colors.foreground
    readonly property alias hovered: layer.containsMouse
    signal clicked
    implicitHeight: 36
    implicitWidth: row.implicitWidth + 32
    radius: height / 2
    color: filled ? Colors.accent : style === "text" ? "transparent" : Colors.raised
    opacity: enabled ? 1 : 0.6
    Behavior on color {
        CAnim {}
    }
    RowLayout {
        id: row
        property int alignment: Qt.AlignHCenter
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        spacing: 8
        Item {
            Layout.fillWidth: row.alignment !== Qt.AlignLeft
            visible: Layout.fillWidth
        }
        Icon {
            visible: root.icon.length > 0
            text: root.icon
            size: root.fontSize + 3
            color: root.contentColor
        }
        ShellText {
            visible: root.text.length > 0
            text: root.text
            color: root.contentColor
            font.pixelSize: root.fontSize
            font.weight: Font.Medium
            Layout.fillWidth: row.alignment === Qt.AlignLeft
            Layout.maximumWidth: root.width - 32
        }
        Item {
            Layout.fillWidth: true
            visible: true
        }
    }
    StateLayer {
        id: layer
        tint: root.filled ? Colors.onAccent : Colors.foreground
        onClicked: root.clicked()
    }
    Tooltip {
        target: layer
        text: root.tooltip
    }
}
