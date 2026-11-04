pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import "../services"

ShellRoot {
    id: root
    property bool suspendPending: Quickshell.env("QS_SUSPEND_AFTER_LOCK") === "1"
    // Shale's primary monitor carries the prompt; other screens stay dark.
    readonly property string primaryScreen: Quickshell.env("QS_LOCK_PRIMARY") || ""
    Component.onCompleted: Quickshell.watchFiles = false
    LockBackdrop {
        id: backdrop
    }
    LockContext {
        id: lockContext
        onUnlocked: {
            lock.locked = false;
            Qt.quit();
        }
    }
    WlSessionLock {
        id: lock
        locked: backdrop.ready
        onSecureChanged: {
            if (secure)
                lockContext.begin();
            if (secure && root.suspendPending) {
                root.suspendPending = false;
                suspendDelay.start();
            }
        }
        WlSessionLockSurface {
            id: surface
            color: LockTheme.background
            readonly property var content: Shale.contentFor(surface.screen)
            readonly property bool primary: !root.primaryScreen || (surface.screen !== null && surface.screen.name === root.primaryScreen)
            LockSurface {
                anchors.fill: parent
                anchors.leftMargin: surface.content.x
                anchors.topMargin: surface.content.y
                anchors.rightMargin: Math.max(0, surface.width - surface.content.x - surface.content.width)
                anchors.bottomMargin: Math.max(0, surface.height - surface.content.y - surface.content.height)
                visible: surface.primary
                context: lockContext
                snapshot: surface.screen ? (backdrop.snapshots[surface.screen.name] || "") : ""
            }
        }
    }
    Timer {
        id: suspendDelay
        interval: 200
        onTriggered: {
            if (lock.secure)
                Quickshell.execDetached(["sh", "-c", LockTheme.suspendCommand]);
        }
    }
    IpcHandler {
        target: "lock"
        function suspend(): void {
            if (lock.secure)
                suspendDelay.start();
            else
                root.suspendPending = true;
        }
        function status(): string {
            return lock.secure ? "locked" : "locking";
        }
    }
}
