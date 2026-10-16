import QtQuick
import QtQuick.Layouts
import "../components"
import ".."

Item {
    id: root
    required property var screen
    property string popout
    property real padding: 10
    property bool pill: false
    default property alias content: row.data
    readonly property bool current: popout.length > 0 && ShellState.page === popout && ShellState.sameScreen(ShellState.activeScreen, screen)
    readonly property alias hovered: area.containsMouse
    signal clicked
    signal rightClicked
    signal scrolled(int delta)
    implicitWidth: row.implicitWidth + padding * 2
    implicitHeight: 30
    function centerX() {
        return mapToItem(null, width / 2, 0).x;
    }
    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: root.current ? Colors.container : root.pill ? Colors.surface : "transparent"
        Behavior on color {
            CAnim {}
        }
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: Colors.foreground
            opacity: area.pressed ? 0.12 : area.containsMouse ? 0.06 : 0
            Behavior on opacity {
                NumberAnimation {
                    duration: Style.durSmall
                }
            }
        }
    }
    RowLayout {
        id: row
        anchors.centerIn: parent
        spacing: 6
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        onClicked: e => {
            if (e.button === Qt.RightButton)
                return root.rightClicked();
            if (root.popout)
                ShellState.open(root.popout, root.screen, root.centerX());
            root.clicked();
        }
        onContainsMouseChanged: {
            if (containsMouse && root.popout && ShellState.page !== "" && ShellState.sameScreen(ShellState.activeScreen, root.screen))
                ShellState.switchTo(root.popout, root.centerX());
        }
        onWheel: e => root.scrolled(e.angleDelta.y)
    }
}
