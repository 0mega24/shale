pragma Singleton
import QtQuick
import Quickshell
import Quickshell.Io

Singleton {
    id: root
    property var status: ({
            available: false,
            wifi: false,
            connections: [],
            networks: []
        })
    property string error: ""
    readonly property bool busy: action.running
    property string pending: ""
    // Only user-facing links; hides loopback, docker/virtual bridges, etc.
    readonly property var connections: (status.connections ?? []).filter(c => ["802-11-wireless", "802-3-ethernet", "vpn", "wireguard", "gsm", "bluetooth"].includes(c.type))
    readonly property var primary: connections[0] ?? null
    readonly property bool wired: primary?.type === "802-3-ethernet"
    readonly property var activeNetwork: status.networks?.find(n => n.active) ?? null
    readonly property int strength: activeNetwork?.strength ?? 0
    readonly property string label: primary ? primary.name : status.wifi ? "Disconnected" : "Wi-Fi off"
    readonly property string icon: {
        if (wired)
            return "󰈀";
        if (!primary)
            return status.wifi ? "󰤯" : "󰤮";
        return strength > 75 ? "󰤨" : strength > 50 ? "󰤥" : strength > 25 ? "󰤢" : "󰤟";
    }
    function strengthIcon(s) {
        return s > 75 ? "󰤨" : s > 50 ? "󰤥" : s > 25 ? "󰤢" : "󰤟";
    }

    function refresh() {
        if (!poll.running)
            poll.running = true;
    }
    function run(request) {
        if (busy)
            return;
        error = "";
        pending = JSON.stringify(request) + "\n";
        action.running = true;
    }
    Process {
        id: poll
        command: ["python3", Qt.resolvedUrl("../scripts/network.py").toString().replace("file://", ""), "status"]
        running: true
        stdout: StdioCollector {
            onStreamFinished: {
                try {
                    root.status = JSON.parse(text);
                } catch (e) {
                    root.error = "NetworkManager status unavailable";
                }
            }
        }
    }
    Timer {
        interval: 10000
        running: true
        repeat: true
        onTriggered: root.refresh()
    }
    Process {
        id: action
        command: ["python3", Qt.resolvedUrl("../scripts/network.py").toString().replace("file://", ""), "action"]
        stdinEnabled: true
        onStarted: {
            write(root.pending);
            root.pending = "";
        }
        stdout: StdioCollector {
            onStreamFinished: {
                try {
                    root.error = JSON.parse(text).error || "";
                } catch (e) {
                    root.error = "Network operation failed";
                }
                root.refresh();
            }
        }
    }
}
