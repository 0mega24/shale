pragma Singleton
import QtQuick
import Quickshell
import Quickshell.Io
import ".."

Singleton {
    id: root
    readonly property string path: Settings.wallpaper

    function pick(text) {
        let best = null, bestScore = -1;
        for (const line of text.split("\n")) {
            const m = line.match(/^\s*(\d+):.*?(#[0-9A-Fa-f]{6})/);
            if (!m)
                continue;
            const c = Qt.color(m[2]);
            const l = c.hslLightness, s = c.hslSaturation;
            const usable = l > 0.12 && l < 0.88 ? 1 : 0.15;
            const score = parseInt(m[1]) * (0.15 + s * s) * usable * (1 - Math.abs(l - 0.5));
            if (score > bestScore) {
                bestScore = score;
                best = m[2];
            }
        }
        return best;
    }
    onPathChanged: extract()
    function extract() {
        if (!path || !Settings.ready)
            return;
        extractor.command = ["magick", path + "[0]", "-resize", "96x96^", "-colors", "8", "-format", "%c", "histogram:info:-"];
        extractor.running = true;
    }
    property Connections ready: Connections {
        target: Settings
        function onReadyChanged() {
            root.extract();
        }
    }
    Process {
        id: extractor
        stdout: StdioCollector {
            onStreamFinished: {
                const seed = root.pick(text);
                if (seed)
                    Settings.seedColor = seed;
            }
        }
    }
}
