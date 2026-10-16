import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import ".."

ColumnLayout {
    id: root
    width: 420
    spacing: 12
    readonly property var flow: ShellState.polkit?.flow ?? null
    RowLayout {
        spacing: 12
        Rectangle {
            implicitWidth: 44
            implicitHeight: 44
            radius: 14
            color: Colors.container
            Icon {
                anchors.centerIn: parent
                text: "󰒃"
                size: 22
                color: Colors.accent
            }
        }
        ColumnLayout {
            spacing: 0
            ShellText {
                text: "Authentication required"
                font.pixelSize: Style.fontLarge
                font.weight: Font.DemiBold
            }
            ShellText {
                text: root.flow?.actionId ?? ""
                color: Colors.muted
                font.pixelSize: Style.fontSmall
            }
        }
    }
    ShellText {
        Layout.fillWidth: true
        text: root.flow?.message ?? ""
        wrapMode: Text.WordWrap
    }
    Field {
        id: input
        Layout.fillWidth: true
        icon: "󰌾"
        placeholderText: root.flow?.inputPrompt || "Password"
        echoMode: root.flow?.responseVisible ? TextInput.Normal : TextInput.Password
        enabled: root.flow?.isResponseRequired ?? false
        focus: true
        Component.onCompleted: forceActiveFocus()
        onEnabledChanged: if (enabled) forceActiveFocus()
        onAccepted: {
            root.flow.submit(text);
            clear();
        }
    }
    ShellText {
        Layout.fillWidth: true
        visible: text.length > 0
        text: root.flow?.supplementaryMessage ?? ""
        color: root.flow?.supplementaryIsError ? Colors.red : Colors.muted
        wrapMode: Text.WordWrap
    }
    RowLayout {
        Layout.fillWidth: true
        Item {
            Layout.fillWidth: true
        }
        ActionButton {
            text: "Cancel"
            style: "text"
            onClicked: root.flow.cancelAuthenticationRequest()
        }
        ActionButton {
            text: "Authenticate"
            style: "filled"
            enabled: input.enabled
            onClicked: input.accepted()
        }
    }
}
