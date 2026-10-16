import QtQuick
import ".."

Item {
    id: root
    property real value: 0          // 0..1
    property string icon
    property bool muted: false
    property bool showValue: true
    property real step: 0.05
    readonly property alias pressed: area.pressed
    signal moved(real value)
    signal iconClicked
    implicitHeight: 40
    implicitWidth: 240
    property real shown: value
    Behavior on shown {
        enabled: !area.pressed
        Anim {
            duration: Style.durSmall
            easing.bezierCurve: Style.standard
        }
    }
    function set(v) {
        v = Math.max(0, Math.min(1, v));
        shown = v;
        moved(v);
    }
    Rectangle {
        id: track
        anchors.fill: parent
        radius: height / 2
        color: Colors.raised
        clip: true
        Rectangle {
            width: Math.max(parent.height, parent.width * root.shown)
            height: parent.height
            radius: height / 2
            color: root.muted ? Colors.muted : Colors.accent
            Behavior on color {
                CAnim {}
            }
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        preventStealing: true
        property bool onIcon: false
        onPressed: e => {
            onIcon = root.icon.length > 0 && e.x < root.height;
            if (!onIcon)
                root.set(e.x / width);
        }
        onPositionChanged: e => {
            if (pressed && !onIcon)
                root.set(e.x / width);
        }
        onClicked: {
            if (onIcon)
                root.iconClicked();
        }
        onWheel: e => root.set(root.value + (e.angleDelta.y > 0 ? root.step : -root.step))
    }
    Icon {
        x: (root.height - width) / 2
        anchors.verticalCenter: parent.verticalCenter
        text: root.icon
        size: 18
        color: Colors.onAccent
    }
    ShellText {
        visible: root.showValue
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        text: Math.round(root.shown * 100) + "%"
        font.pixelSize: Style.fontSmall
        font.weight: Font.DemiBold
        color: root.shown > 0.88 ? Colors.onAccent : Colors.muted
    }
}
