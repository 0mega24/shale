pragma Singleton
import QtQuick
import Quickshell

QtObject {
    id: root
    // popout pages: dashboard, controls, network, bluetooth, audio,
    // notifications, session, tray, appearance
    property string page: ""
    // launcher pages: launcher, windows, run
    property string launcher: ""
    property var activeScreen: null
    property var focusedScreen: null
    // Horizontal center (in screen coordinates) the popout is anchored to.
    property real anchorX: -1
    property var trayItem: null
    property int dashTab: 0
    property var polkit: null
    property bool caffeine: false
    // OSD: "volume", "brightness", "mic" while visible.
    property string osd: ""
    property real osdValue: 0
    property bool osdMuted: false
    property int osdSerial: 0

    readonly property bool anyOpen: page.length > 0 || launcher.length > 0 || (polkit ? polkit.isActive === true : false)

    // Screens are compared by output name: after a restart (including the
    // crash handler's relaunch) the same monitor can be a different object.
    function sameScreen(a, b) {
        return !!a && !!b && a.name === b.name;
    }
    function screenOr(screen) {
        return screen || focusedScreen || activeScreen || Quickshell.screens[0];
    }
    // Toggle a popout. Without an anchor, popouts open under their bar widget.
    function open(name, screen, x) {
        if (["launcher", "windows", "run"].includes(name))
            return openLauncher(name, screen);
        const target = screenOr(screen);
        if (page === name && sameScreen(activeScreen, target)) {
            page = "";
            return;
        }
        launcher = "";
        activeScreen = target;
        anchorX = x === undefined ? -1 : x;
        page = name;
    }
    function switchTo(name, x) {
        if (page === "" || page === name)
            return;
        anchorX = x;
        page = name;
    }
    function openLauncher(name, screen) {
        const target = screenOr(screen);
        page = "";
        if (launcher === name && sameScreen(activeScreen, target)) {
            launcher = "";
            return;
        }
        activeScreen = target;
        launcher = name;
    }
    function close() {
        page = "";
        launcher = "";
    }
    function showOsd(kind, value, muted) {
        osd = kind;
        osdValue = value;
        osdMuted = !!muted;
        osdSerial++;
    }
    // Screenshot picker: "region", "window", "screen", or "full" (instant).
    property string shotMode: "region"
    property int shotSerial: 0
    function screenshot(mode) {
        shotMode = mode || "region";
        shotSerial++;
    }
    function lock(suspendAfter) {
        close();
        Quickshell.execDetached([Qt.resolvedUrl("scripts/shellctl").toString().replace("file://", ""), suspendAfter ? "suspend" : "lock"]);
    }
}
