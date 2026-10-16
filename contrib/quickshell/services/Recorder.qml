pragma Singleton
import QtQuick
import Quickshell
import Quickshell.Io

// Screen recording state. The recording itself runs in scripts/record,
// detached from the shell, so reloading or restarting the shell never cuts a
// recording short. This service only starts/stops it and polls its state.
Singleton {
    id: root
    property bool recording: false
    property real startedAt: 0
    property string file: ""
    property int elapsed: 0
    readonly property string script: Qt.resolvedUrl("../scripts/record").toString().replace("file://", "")

    function format(seconds) {
        const m = Math.floor(seconds / 60), s = seconds % 60;
        return (m < 10 ? "0" : "") + m + ":" + (s < 10 ? "0" : "") + s;
    }
    // Region in global logical coordinates, as wf-recorder's -g expects.
    function start(x, y, w, h) {
        if (recording)
            return;
        // H.264 with 4:2:0 chroma needs even dimensions.
        w = Math.max(2, Math.round(w) - Math.round(w) % 2);
        h = Math.max(2, Math.round(h) - Math.round(h) % 2);
        Quickshell.execDetached([script, "start", Math.round(x) + "," + Math.round(y) + " " + w + "x" + h]);
        recording = true;
        startedAt = Date.now();
        elapsed = 0;
        poll.restart();
    }
    function stop() {
        Quickshell.execDetached([script, "stop"]);
    }

    Process {
        id: status
        command: [root.script, "status"]
        stdout: StdioCollector {
            onStreamFinished: {
                const parts = text.trim().split(" ");
                root.recording = parts[0] === "recording";
                if (root.recording) {
                    root.startedAt = parseInt(parts[1]) * 1000;
                    root.file = parts.slice(2).join(" ");
                    root.elapsed = Math.max(0, Math.round((Date.now() - root.startedAt) / 1000));
                }
            }
        }
    }
    // Poll every second; this also picks up a recording that was started
    // before the shell restarted.
    Timer {
        id: poll
        interval: 1000
        repeat: true
        running: true
        triggeredOnStart: true
        onTriggered: {
            if (!status.running)
                status.running = true;
        }
    }
}
