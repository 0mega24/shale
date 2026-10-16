pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Wayland

ShellRoot {
    id: root
    property bool suspendPending: Quickshell.env("QS_SUSPEND_AFTER_LOCK") === "1"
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
            LockSurface {
                anchors.fill: parent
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
