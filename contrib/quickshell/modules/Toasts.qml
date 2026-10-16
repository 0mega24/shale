pragma ComponentBehavior: Bound
import QtQuick
import "../components"
import "../services"
import ".."

Item {
    id: root
    implicitWidth: 400
    implicitHeight: column.implicitHeight + 24
    Column {
        id: column
        x: 12
        y: 12
        width: root.implicitWidth - 24
        spacing: 8
        move: Transition {
            Anim {
                properties: "y"
            }
        }
        Repeater {
            model: Notifs.toasts
            NotificationCard {
                id: card
                required property var modelData
                width: column.width
                notification: modelData
                onDismissed: Notifs.dropToast(modelData.id)
                Timer {
                    interval: 6000
                    running: !card.hovered && card.notification.urgency !== 2
                    onTriggered: Notifs.dropToast(card.modelData.id)
                }
            }
        }
    }
}
