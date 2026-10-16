pragma Singleton
import QtQuick
import Quickshell
import Quickshell.Io

// One long-lived sampler that only runs while something displays the stats.
Singleton {
    id: root
    property int users: 0
    readonly property bool active: users > 0
    property real cpu: 0
    property real memUsed: 0
    property real memTotal: 1
    property real diskUsed: 0
    property real diskTotal: 1
    property real temp: 0
    property real uptime: 0
    readonly property real memPercent: memUsed / Math.max(1, memTotal)
    readonly property real diskPercent: diskUsed / Math.max(1, diskTotal)
    property var cpuHistory: []

    function formatUptime() {
        const m = Math.floor(uptime / 60);
        const d = Math.floor(m / 1440), h = Math.floor(m % 1440 / 60), min = m % 60;
        return (d ? d + "d " : "") + (h ? h + "h " : "") + min + "m";
    }

    property real gpu: 0
    property real gpuVideo: 0
    property int gpuFreq: 0
    property int gpuMaxFreq: 0
    property var gpuClients: []
    // Real mounted filesystems: [{mount, fs, used, total}] in GB.
    property var mounts: []
    // Top processes: {count, byCpu: [...], byMem: [...]} with {pid, name, cpu, mem}.
    property var processes: ({
            count: 0,
            byCpu: [],
            byMem: []
        })
    property var gpuHistory: []
    property var memHistory: []
    // Shale compositor state (null when Shale is not reachable).
    property var shale: null
    property var fpsHistory: []

    Process {
        running: root.active
        command: ["python3", "-u", Qt.resolvedUrl("../scripts/stats.py").toString().replace("file://", "")]
        stdout: SplitParser {
            onRead: line => {
                try {
                    const d = JSON.parse(line);
                    root.cpu = d.cpu;
                    root.memUsed = d.memUsed;
                    root.memTotal = d.memTotal;
                    root.diskUsed = d.diskUsed;
                    root.diskTotal = d.diskTotal;
                    root.temp = d.temp;
                    root.uptime = d.uptime;
                    root.gpu = d.gpu.render;
                    root.gpuVideo = d.gpu.video;
                    root.gpuFreq = d.gpu.freq;
                    root.gpuMaxFreq = d.gpu.maxFreq;
                    root.gpuClients = d.gpu.clients;
                    root.mounts = d.mounts ?? [];
                    if (d.processes)
                        root.processes = d.processes;
                    root.shale = d.shale;
                    root.cpuHistory = root.cpuHistory.concat([d.cpu]).slice(-30);
                    root.gpuHistory = root.gpuHistory.concat([d.gpu.render]).slice(-30);
                    root.memHistory = root.memHistory.concat([100 * d.memUsed / Math.max(1, d.memTotal)]).slice(-30);
                    if (d.shale)
                        root.fpsHistory = root.fpsHistory.concat([d.shale.fps]).slice(-30);
                } catch (e) {}
            }
        }
    }
}
