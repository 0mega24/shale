import QtQuick
import ".."

// In-window tooltip below its parent: never creates a native popup surface.
Rectangle {
    id: root
    required property var target
    property string text
    readonly property bool show: text.length > 0 && target.containsMouse && !target.pressed
    visible: opacity > 0
    opacity: 0
    z: 1000
    width: label.implicitWidth + 16
    height: label.implicitHeight + 10
    radius: 8
    color: Colors.raised
    border.color: Colors.border
    y: parent.height + 8
    function place() {
        const origin = parent.mapToItem(null, 0, 0);
        const wanted = (parent.width - width) / 2;
        const windowWidth = Window.width > 0 ? Window.width : 1e6;
        x = Math.max(4 - origin.x, Math.min(windowWidth - 4 - origin.x - width, wanted));
    }
    Timer {
        id: delay
        interval: 600
        onTriggered: {
            root.place();
            root.opacity = 1;
        }
    }
    onShowChanged: {
        if (show)
            delay.restart();
        else {
            delay.stop();
            opacity = 0;
        }
    }
    Behavior on opacity {
        NumberAnimation {
            duration: Style.durSmall
        }
    }
    ShellText {
        id: label
        anchors.centerIn: parent
        text: root.text
        font.pixelSize: Style.fontSmall
    }
}
