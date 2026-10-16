pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Quickshell.Widgets
import "../services"
import ".."

Rectangle {
    id: root
    required property var notification
    property bool expanded: false
    readonly property alias hovered: hover.hovered
    readonly property string image: Notifs.icon(notification)
    readonly property bool critical: notification?.urgency === 2
    signal dismissed
    implicitHeight: content.implicitHeight + 24
    radius: Style.radius
    color: critical ? Colors.alpha(Colors.red, 0.18) : Colors.surface
    HoverHandler {
        id: hover
    }
    TapHandler {
        onTapped: {
            const live = Notifs.lookup(root.notification.id);
            const def = live?.actions?.find(a => a.identifier === "default");
            if (def)
                def.invoke();
            else
                root.expanded = !root.expanded;
        }
    }
    RowLayout {
        id: content
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            margins: 12
        }
        spacing: 12
        Rectangle {
            Layout.alignment: Qt.AlignTop
            implicitWidth: 40
            implicitHeight: 40
            radius: 12
            color: Colors.container
            Icon {
                anchors.centerIn: parent
                visible: img.status !== Image.Ready
                text: root.critical ? "󰀦" : "󰂚"
                size: 20
                color: root.critical ? Colors.red : Colors.accent
            }
            ClippingRectangle {
                anchors.fill: parent
                radius: 12
                color: "transparent"
                Image {
                    id: img
                    anchors.fill: parent
                    source: root.image
                    fillMode: Image.PreserveAspectCrop
                    sourceSize.width: 80
                    sourceSize.height: 80
                    asynchronous: true
                }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                Layout.fillWidth: true
                ShellText {
                    Layout.fillWidth: true
                    text: root.notification?.summary || root.notification?.appName || ""
                    font.weight: Font.DemiBold
                }
                ShellText {
                    text: root.notification?.appName || ""
                    color: Colors.muted
                    font.pixelSize: Style.fontSmall
                    Layout.maximumWidth: 120
                }
                IconButton {
                    implicitWidth: 24
                    implicitHeight: 24
                    icon: "󰅖"
                    iconSize: 14
                    onClicked: root.dismissed()
                }
            }
            ShellText {
                Layout.fillWidth: true
                visible: text.length > 0
                text: root.notification?.body || ""
                color: Colors.muted
                wrapMode: Text.Wrap
                maximumLineCount: root.expanded ? 12 : 3
            }
            Flow {
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 6
                visible: actionRepeater.count > 0
                Repeater {
                    id: actionRepeater
                    model: (root.notification?.actions ?? []).filter(a => a.identifier !== "default")
                    ActionButton {
                        required property var modelData
                        implicitHeight: 30
                        text: modelData.text
                        fontSize: Style.fontSmall + 1
                        onClicked: modelData.invoke()
                    }
                }
            }
        }
    }
}
