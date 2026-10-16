import QtQuick
import QtQuick.Layouts
import ".."

RowLayout {
    id: root
    property string icon
    property string label
    property string sublabel
    property bool checked
    signal toggled
    spacing: 12
    Icon {
        visible: root.icon.length > 0
        text: root.icon
        size: 18
        color: Colors.muted
    }
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 0
        ShellText {
            Layout.fillWidth: true
            text: root.label
        }
        ShellText {
            Layout.fillWidth: true
            visible: text.length > 0
            text: root.sublabel
            color: Colors.muted
            font.pixelSize: Style.fontSmall
            wrapMode: Text.WordWrap
        }
    }
    Toggle {
        checked: root.checked
        onToggled: root.toggled()
    }
}
