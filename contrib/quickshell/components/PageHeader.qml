import QtQuick
import QtQuick.Layouts
import ".."

RowLayout {
    id: root
    property string title
    property string back: ""
    default property alias actions: extra.data
    spacing: 6
    IconButton {
        visible: root.back.length > 0
        icon: "󰁍"
        onClicked: ShellState.page = root.back
    }
    ShellText {
        Layout.fillWidth: true
        Layout.leftMargin: root.back ? 0 : 4
        text: root.title
        font.pixelSize: Style.fontTitle
        font.weight: Font.DemiBold
    }
    RowLayout {
        id: extra
        spacing: 4
    }
}
