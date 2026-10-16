pragma Singleton
import QtQuick
import Quickshell
import Quickshell.Io
import ".."

Singleton {
    id: root
    property string device: ""
    property int max: 0
    property int raw: -1
    readonly property bool available: device !== "" && max > 0
    readonly property int percent: available && raw >= 0 ? Math.round(raw * 100 / max) : 0
    property int pending: -1
    property bool settled: false

    onPercentChanged: if (settled) ShellState.showOsd("brightness", percent / 100, false)

    function setPercent(value) {
        pending = Math.max(1, Math.min(100, Math.round(value)));
        if (!setter.running)
            apply();
    }
    function apply() {
        if (pending < 0)
            return;
        const value = pending;
        pending = -1;
        setter.command = ["brightnessctl", "-q", "set", value + "%"];
        setter.running = true;
    }
    Process {
        running: true
        command: ["sh", "-c", "for d in /sys/class/backlight/*; do [ -r \"$d/max_brightness\" ] && { echo \"$d\"; cat \"$d/max_brightness\"; break; }; done"]
        stdout: StdioCollector {
            onStreamFinished: {
                const lines = text.trim().split("\n");
                if (lines.length >= 2) {
                    root.max = parseInt(lines[1]) || 0;
                    root.device = lines[0];
                }
            }
        }
    }
    FileView {
        id: current
        path: root.device ? root.device + "/brightness" : ""
        printErrors: false
        onLoaded: {
            root.raw = parseInt(text()) || 0;
            settleTimer.start();
        }
    }
    Timer {
        id: settleTimer
        interval: 1000
        onTriggered: root.settled = true
    }
    Timer {
        interval: 400
        repeat: true
        running: root.available
        onTriggered: current.reload()
    }
    Process {
        id: setter
        onExited: root.apply()
    }
}
