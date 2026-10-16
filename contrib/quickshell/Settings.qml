pragma Singleton
import QtQuick
import Quickshell
import Quickshell.Io

QtObject {
    id: root
    // dusk, dawn, ocean, dynamic (dark, from wallpaper), dynamic-light
    property string theme: "dynamic"
    property string wallpaper: Quickshell.env("HOME") + "/.config/assets/skyline.jpg"
    property string wallpaperDirectory: Quickshell.env("HOME") + "/Pictures"
    property string terminal: "ghostty"
    property bool showStats: false
    property bool idleLock: false
    property int lockTimeout: 300
    property bool doNotDisturb: false
    property string suspendCommand: "loginctl suspend"
    property bool frame: false
    property bool shadows: true
    property int frameThickness: 6
    // Opacity of the bar/drawer surface; cards and pills inside stay solid.
    property real panelOpacity: 0.78
    property bool use24Hour: true
    property string seedColor: "#b2aac6"
    // Resolved colors, written for the separate lock process to read.
    property var palette: ({})
    property var launchCounts: ({})
    property bool ready: false

    readonly property var keys: ["theme", "wallpaper", "wallpaperDirectory", "terminal", "showStats", "idleLock", "lockTimeout", "doNotDisturb", "suspendCommand", "frame", "shadows", "frameThickness", "panelOpacity", "use24Hour", "seedColor", "palette", "launchCounts"]

    function save() {
        if (!ready)
            return;
        const data = {};
        for (const key of keys)
            data[key] = root[key];
        store.setText(JSON.stringify(data, null, 2) + "\n");
    }
    function recordLaunch(id) {
        const counts = Object.assign({}, launchCounts);
        counts[id] = (counts[id] || 0) + 1;
        launchCounts = counts;
    }
    // Wait for changes to settle before writing settings.
    property Timer saveTimer: Timer {
        interval: 300
        onTriggered: root.save()
    }
    function queueSave() {
        if (ready)
            saveTimer.restart();
    }
    onThemeChanged: queueSave()
    onWallpaperChanged: queueSave()
    onWallpaperDirectoryChanged: queueSave()
    onTerminalChanged: queueSave()
    onShowStatsChanged: queueSave()
    onIdleLockChanged: queueSave()
    onLockTimeoutChanged: queueSave()
    onDoNotDisturbChanged: queueSave()
    onSuspendCommandChanged: queueSave()
    onFrameChanged: queueSave()
    onShadowsChanged: queueSave()
    onFrameThicknessChanged: queueSave()
    onPanelOpacityChanged: queueSave()
    onUse24HourChanged: queueSave()
    onSeedColorChanged: queueSave()
    onPaletteChanged: queueSave()
    onLaunchCountsChanged: queueSave()

    property FileView store: FileView {
        path: Qt.resolvedUrl("settings.json").toString().replace("file://", "")
        printErrors: false
        onLoaded: {
            try {
                const data = JSON.parse(text());
                for (const key of root.keys)
                    if (data[key] !== undefined && data[key] !== null && typeof data[key] === typeof root[key])
                        root[key] = data[key];
            } catch (e) {
                console.warn("Invalid settings.json; using defaults:", e);
            }
            root.ready = true;
        }
        onLoadFailed: root.ready = true
        onSaveFailed: console.warn("Could not save shell settings")
    }
}
