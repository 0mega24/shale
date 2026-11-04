pragma Singleton
import QtQuick
import Quickshell
import Quickshell.Io

Singleton {
    id: root
    property var monitors: []
    property var outputs: []
    property string lastReport: ""
    readonly property string focusedOutput: {
        const focused = monitors.find(m => m.focused);
        const output = focused ? outputs.find(o => o.id === focused.id) : null;
        return output ? output.connector || output.name : "";
    }
    function parseReport(raw) {
        const line = raw.startsWith("report ") ? raw.slice(7) : raw;
        if (!line.startsWith("W"))
            return;
        lastReport = line.slice(1).split(":")[0];
        rebuild();
        if (!outputQuery.running)
            outputQuery.running = true;
    }
    function rebuild() {
        // Monitor IDs can contain f/F, which are also desktop state letters.
        // Match known IDs from query -M instead of guessing where IDs end.
        const ids = outputs.filter(o => typeof o.id === "string").map(o => o.id.slice(2)).sort((a, b) => b.length - a.length);
        if (ids.length === 0)
            return;
        const blocks = new RegExp("([Mm])(" + ids.join("|") + ")(?=[oOfFuU])([^Mm]*)", "g");
        const parsed = [];
        let block;
        while ((block = blocks.exec(lastReport)) !== null) {
            const desktops = [];
            const regex = /([oOfFuU])([^oOfFuU]*)/g;
            let match;
            while ((match = regex.exec(block[3])) !== null)
                desktops.push({
                    letter: match[1],
                    name: match[2]
                });
            parsed.push({
                id: "0x" + block[2],
                focused: block[1] === "M",
                desktops
            });
        }
        monitors = parsed;
    }
    // Layer-shell windows are positioned inside Shale's underscan area.
    // Coordinates returned here are relative to the physical output.
    function contentFor(screen) {
        const output = outputs.find(o => o.connector === screen?.name || o.name === screen?.name);
        const full = output?.rectangle;
        const content = output?.content_rectangle;
        return content && full ? {
            x: content.x - full.x, y: content.y - full.y,
            width: content.width, height: content.height
        } : { x: 0, y: 0, width: screen?.width ?? 1, height: screen?.height ?? 1 };
    }
    function desktopsFor(name) {
        const output = outputs.find(o => o.connector === name || o.name === name);
        const monitor = output ? monitors.find(m => m.id === output.id) : null;
        return monitor ? monitor.desktops : [];
    }
    // Array arguments go straight to shalec: actions never need shell quoting.
    function command(args) {
        Quickshell.execDetached([Qt.resolvedUrl("../scripts/shalec").toString().replace("file://", ""), ...args]);
    }
    function overview(mode = "expose", filter = "all-desktops", layout = "natural") {
        command(["overview", "toggle", "--mode", mode, "--filter", filter, "--layout", layout]);
    }
    function closeOverview() { command(["overview", "close"]); }
    function focusWindow(id) { command(["node", id, "-f"]); }
    function closeWindow(id) { command(["node", id, "-c"]); }
    function focus(screenName, desktop) {
        Quickshell.execDetached([Qt.resolvedUrl("../scripts/shalec").toString().replace("file://", ""), "desktop", screenName + "/" + desktop, "-f"]);
    }
    property Process initial: Process {
        command: [Qt.resolvedUrl("../scripts/shalec").toString().replace("file://", ""), "wm", "-g"]
        running: true
        stdout: SplitParser {
            onRead: line => root.parseReport(line)
        }
    }
    property Process subscription: Process {
        command: [Qt.resolvedUrl("../scripts/shalec").toString().replace("file://", ""), "subscribe", "report"]
        running: true
        stdout: SplitParser {
            onRead: line => root.parseReport(line)
        }
        onExited: retry.restart()
    }
    property Timer retry: Timer {
        interval: 5000
        onTriggered: {
            subscription.running = true;
            initial.running = true;
        }
    }
    // Config commands can change geometry without changing workspace state.
    property Timer geometryRefresh: Timer {
        interval: 2000
        running: true
        repeat: true
        triggeredOnStart: true
        onTriggered: if (!outputQuery.running) outputQuery.running = true
    }
    property Process outputQuery: Process {
        command: [Qt.resolvedUrl("../scripts/shalec").toString().replace("file://", ""), "query", "-M", "--json"]
        stdout: StdioCollector {
            onStreamFinished: {
                try {
                    root.outputs = JSON.parse(text);
                    root.rebuild();
                } catch (e) {}
            }
        }
    }
}
