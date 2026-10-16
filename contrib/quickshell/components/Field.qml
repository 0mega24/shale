import QtQuick
import QtQuick.Controls
import ".."

TextField {
    id: root
    property string icon
    implicitHeight: 44
    color: Colors.foreground
    placeholderTextColor: Colors.muted
    selectionColor: Colors.accent
    selectedTextColor: Colors.onAccent
    font.family: Style.font
    font.pixelSize: 14
    leftPadding: icon ? 44 : 16
    rightPadding: 16
    verticalAlignment: TextInput.AlignVCenter
    background: Rectangle {
        color: Colors.raised
        radius: height / 2
        border.width: root.activeFocus ? 2 : 0
        border.color: Colors.accent
        Icon {
            visible: root.icon.length > 0
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            text: root.icon
            size: 18
            color: root.activeFocus ? Colors.accent : Colors.muted
        }
    }
}
