pragma ComponentBehavior: Bound
import QtQuick
import "../components"
import ".."

Item {
    id: root
    property string page
    property var screen
    property bool detachedDashboard: false
    property Item dashboardItem: null
    readonly property int pad: 18
    readonly property var sources: ({
            dashboard: "Dashboard.qml",
            controls: "Controls.qml",
            network: "NetworkPage.qml",
            bluetooth: "BluetoothPage.qml",
            audio: "AudioPage.qml",
            notifications: "NotificationsPage.qml",
            session: "SessionPage.qml",
            tray: "TrayPage.qml",
            appearance: "AppearancePage.qml",
            polkit: "PolkitPage.qml"
        })
    // Keep the last page while the drawer closes so it does not go blank.
    property string shown: page
    onPageChanged: {
        if (page)
            shown = page;
    }
    readonly property Item current: {
        if (root.detachedDashboard && root.shown === "dashboard")
            return root.dashboardItem;
        for (let i = 0; i < loaders.count; i++) {
            const l = loaders.itemAt(i);
            if (l && l.name === shown)
                return l.item;
        }
        return null;
    }
    implicitWidth: current ? current.width + pad * 2 : 0
    implicitHeight: current ? current.implicitHeight + pad * 2 : 0

    Repeater {
        id: loaders
        model: Object.keys(root.sources)
        Loader {
            id: loader
            required property string modelData
            readonly property string name: modelData
            readonly property bool isCurrent: root.shown === name
            x: root.pad
            y: root.pad + (isCurrent ? 0 : 10)
            active: !(root.detachedDashboard && name === "dashboard") && (isCurrent || opacity > 0)
            opacity: isCurrent ? 1 : 0
            source: root.sources[name]
            Behavior on opacity {
                Anim {
                    duration: Style.dur
                    easing.bezierCurve: Style.standard
                }
            }
            Behavior on y {
                Anim {
                    duration: Style.dur
                }
            }
        }
    }
}
