pragma Singleton
pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import Quickshell.Services.Notifications
import ".."

// Notification daemon. `history` holds plain snapshots that survive
// expiration; `toasts` holds the live popups currently on screen.
Singleton {
    id: root
    property var history: []
    property var toasts: []
    readonly property alias tracked: server.trackedNotifications
    readonly property int count: history.length

    function remove(id) {
        history = history.filter(n => n.id !== id);
        dropToast(id);
        const live = lookup(id);
        if (live)
            live.dismiss();
    }
    function dropToast(id) {
        toasts = toasts.filter(n => n.id !== id);
    }
    function lookup(id) {
        return server.trackedNotifications.values.find(n => n.id === id) || null;
    }
    function clear() {
        for (const n of server.trackedNotifications.values.slice())
            n.dismiss();
        history = [];
        toasts = [];
    }
    function icon(n) {
        const image = n?.image || n?.appIcon || "";
        if (!image)
            return "";
        if (image.startsWith("/") )
            return "file://" + image;
        if (image.includes("://") || image.startsWith("image:"))
            return image;
        return Quickshell.iconPath(image, true);
    }

    NotificationServer {
        id: server
        keepOnReload: true
        bodySupported: true
        bodyMarkupSupported: false
        actionsSupported: true
        imageSupported: true
        persistenceSupported: true
        onNotification: notification => {
            notification.tracked = true;
            const id = notification.id;
            const snapshot = {
                id,
                appName: notification.appName,
                appIcon: notification.appIcon,
                image: notification.image,
                summary: notification.summary,
                body: notification.body,
                urgency: notification.urgency,
                time: Date.now(),
                actions: []
            };
            root.history = [snapshot].concat(root.history.filter(n => n.id !== id)).slice(0, 60);
            if (server.trackedNotifications.values.length > 60)
                server.trackedNotifications.values[0].dismiss();
            const critical = notification.urgency === NotificationUrgency.Critical;
            if (!Settings.doNotDisturb || critical)
                root.toasts = [notification].concat(root.toasts.filter(n => n.id !== id)).slice(0, 4);
        }
    }
    Instantiator {
        model: server.trackedNotifications
        delegate: QtObject {
            id: watcher
            required property var modelData
            property Connections closed: Connections {
                target: watcher.modelData
                function onClosed() {
                    root.dropToast(watcher.modelData.id);
                }
            }
            property Timer expiry: Timer {
                interval: watcher.modelData.expireTimeout < 0 ? 8000 : Math.max(1, watcher.modelData.expireTimeout)
                running: watcher.modelData.expireTimeout !== 0 && watcher.modelData.urgency !== NotificationUrgency.Critical
                onTriggered: watcher.modelData.expire()
            }
        }
    }
}
