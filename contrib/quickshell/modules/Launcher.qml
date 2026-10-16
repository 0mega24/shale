pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import Quickshell.Widgets
import "../components"
import "../services"
import ".."

ColumnLayout {
    id: root
    width: 640
    spacing: 10
    readonly property string mode: ShellState.launcher || "launcher"
    readonly property string query: search.text
    readonly property bool calc: query.startsWith("=")
    readonly property bool actionsMode: query.startsWith(">")
    readonly property int rows: 7
    readonly property int rowHeight: 56

    function score(text, q) {
        text = (text || "").toLowerCase();
        if (!q)
            return 1;
        if (text === q)
            return 100;
        if (text.startsWith(q))
            return 80;
        const words = text.split(/[\s\-_.]+/);
        if (words.some(w => w.startsWith(q)))
            return 60;
        if (text.includes(q))
            return 40;
        // Match letters in order, even with gaps. Shorter gaps score higher.
        let i = 0, first = -1, last = 0;
        for (let c = 0; c < text.length && i < q.length; c++)
            if (text[c] === q[i]) {
                if (first < 0)
                    first = c;
                last = c;
                i++;
            }
        return i === q.length ? Math.max(1, 30 - (last - first - q.length)) : 0;
    }
    readonly property var actions: [
        {
            title: "Lock",
            icon: "󰌾",
            run: () => ShellState.lock(false)
        },
        {
            title: "Suspend",
            icon: "󰤄",
            run: () => ShellState.lock(true)
        },
        {
            title: "Session menu",
            icon: "󰐥",
            run: () => ShellState.open("session")
        },
        {
            title: "Toggle light / dark",
            icon: "󰔎",
            run: () => Settings.theme = ({
                    "dynamic": "dynamic-light",
                    "dynamic-light": "dynamic",
                    "dusk": "dawn",
                    "dawn": "dusk",
                    "ocean": "dawn"
                })[Settings.theme] ?? "dynamic"
        },
        {
            title: "Do not disturb",
            icon: "󰂛",
            run: () => Settings.doNotDisturb = !Settings.doNotDisturb
        },
        {
            title: "Keep awake",
            icon: "󰅶",
            run: () => ShellState.caffeine = !ShellState.caffeine
        },
        {
            title: "Wallpaper & appearance",
            icon: "󰸉",
            run: () => ShellState.open("appearance")
        },
        {
            title: "Notifications",
            icon: "󰂚",
            run: () => ShellState.open("notifications")
        },
        {
            title: "Dashboard",
            icon: "󰕮",
            run: () => ShellState.open("dashboard")
        }
    ]
    readonly property var results: {
        const q = query.trim().toLowerCase();
        if (mode === "run") {
            if (!q)
                return [];
            return [
                {
                    title: query.trim(),
                    subtitle: "Run command",
                    glyph: "󰆍",
                    run: () => Quickshell.execDetached(["sh", "-c", query])
                },
                {
                    title: query.trim(),
                    subtitle: "Run in " + Settings.terminal,
                    glyph: "󰞷",
                    run: () => Quickshell.execDetached([Settings.terminal, "-e", "sh", "-c", query + "; exec $SHELL"])
                }
            ];
        }
        if (calc)
            return calcOut.text.trim() ? [
                {
                    title: calcOut.text.trim(),
                    subtitle: "Enter copies the result",
                    glyph: "󰃬",
                    run: () => Quickshell.execDetached(["wl-copy", calcOut.text.trim().replace(/^.*?= */, "")])
                }
            ] : [];
        if (actionsMode) {
            const aq = q.slice(1).trim();
            return actions.map(a => ({
                        title: a.title,
                        glyph: a.icon,
                        subtitle: "Action",
                        run: a.run,
                        s: score(a.title, aq),
                        keep: true
                    })).filter(a => a.s > 0).sort((a, b) => b.s - a.s);
        }
        if (mode === "windows")
            return ToplevelManager.toplevels.values.map(w => ({
                        key: w,
                        // Getters keep titles live (e.g. terminal spinners)
                        // without rebuilding the list on every change.
                        get title() {
                            return w.title;
                        },
                        get subtitle() {
                            return w.appId;
                        },
                        icon: DesktopEntries.heuristicLookup(w.appId)?.icon ?? w.appId,
                        run: () => w.activate(),
                        s: Math.max(score(w.title, q), score(w.appId, q))
                    })).filter(r => r.s > 0).sort((a, b) => b.s - a.s);
        const counts = Settings.launchCounts;
        return DesktopEntries.applications.values.filter(a => !a.noDisplay).map(a => {
            const s = Math.max(score(a.name, q), score(a.genericName, q) * 0.7, (a.keywords || []).reduce((m, k) => Math.max(m, score(k, q) * 0.5), 0), score(a.id, q) * 0.4);
            return {
                title: a.name,
                subtitle: a.comment || a.genericName || "",
                icon: a.icon,
                entry: a,
                s: s > 0 ? s + Math.log2(1 + (counts[a.id] || 0)) * 6 : 0
            };
        }).filter(r => r.s > 0).sort((a, b) => b.s - a.s || a.title.localeCompare(b.title)).slice(0, 60);
    }
    // The model only changes when the set or order of results changes, so
    // rows under the cursor are not recreated by unrelated updates.
    property var shown: []
    function keyOf(r) {
        return r.entry ?? r.key ?? (r.title + "\n" + (r.subtitle ?? ""));
    }
    onResultsChanged: {
        const same = shown.length === results.length && results.every((r, i) => keyOf(r) === keyOf(shown[i]));
        if (!same)
            shown = results;
    }
    Component.onCompleted: shown = results
    function launch(index) {
        const r = shown[index];
        if (!r)
            return;
        if (r.entry) {
            Settings.recordLaunch(r.entry.id);
            if (r.entry.runInTerminal)
                Quickshell.execDetached({
                    command: [Settings.terminal, "-e"].concat(r.entry.command),
                    workingDirectory: r.entry.workingDirectory
                });
            else
                r.entry.execute();
            ShellState.close();
        } else {
            const before = ShellState.page;
            if (!r.keep)
                ShellState.close();
            else
                ShellState.launcher = "";
            r.run();
        }
    }

    Process {
        id: calcProc
        stdout: StdioCollector {
            id: calcOut
        }
    }
    Timer {
        id: calcDebounce
        interval: 120
        onTriggered: {
            const expr = root.query.slice(1).trim();
            if (!expr)
                return;
            calcProc.running = false;
            calcProc.command = ["qalc", "-t", expr];
            calcProc.running = true;
        }
    }
    onQueryChanged: {
        list.currentIndex = 0;
        if (calc)
            calcDebounce.restart();
    }

    ListView {
        id: list
        Layout.fillWidth: true
        Layout.preferredHeight: Math.max(root.rowHeight, Math.min(root.rows, count) * (root.rowHeight + spacing))
        clip: true
        spacing: 2
        model: root.shown
        currentIndex: 0
        verticalLayoutDirection: ListView.BottomToTop
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: Style.durSmall
        highlight: Rectangle {
            radius: Style.radius
            color: Colors.container
        }
        Behavior on Layout.preferredHeight {
            Anim {}
        }
        delegate: Item {
            id: row
            required property var modelData
            required property int index
            width: ListView.view.width
            height: root.rowHeight
            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onEntered: list.currentIndex = row.index
                onClicked: root.launch(row.index)
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 14
                Item {
                    implicitWidth: 34
                    implicitHeight: 34
                    readonly property string iconSource: row.modelData.glyph ? "" : Quickshell.iconPath(row.modelData.icon || "", true)
                    IconImage {
                        anchors.fill: parent
                        visible: parent.iconSource !== ""
                        source: parent.iconSource
                        asynchronous: true
                    }
                    Rectangle {
                        anchors.fill: parent
                        visible: parent.iconSource === ""
                        radius: 10
                        color: Colors.raised
                        Icon {
                            anchors.centerIn: parent
                            visible: !!row.modelData.glyph
                            text: row.modelData.glyph || ""
                            size: 18
                            color: Colors.accent
                        }
                        ShellText {
                            anchors.centerIn: parent
                            visible: !row.modelData.glyph
                            text: (row.modelData.title || "?").charAt(0).toUpperCase()
                            color: Colors.accent
                            font.pixelSize: 16
                            font.weight: Font.Bold
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    ShellText {
                        Layout.fillWidth: true
                        text: row.modelData.title
                        font.weight: row.ListView.isCurrentItem ? Font.DemiBold : Font.Normal
                        font.pixelSize: Style.fontNormal + 1
                    }
                    ShellText {
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: row.modelData.subtitle || ""
                        color: Colors.muted
                        font.pixelSize: Style.fontSmall
                    }
                }
                Icon {
                    visible: row.ListView.isCurrentItem
                    text: "󰌑"
                    size: 16
                    color: Colors.muted
                }
            }
        }
        ColumnLayout {
            anchors.centerIn: parent
            visible: list.count === 0
            ShellText {
                Layout.alignment: Qt.AlignHCenter
                text: root.mode === "run" ? "Type a command" : root.calc ? "Type an expression" : root.mode === "windows" ? "No matching windows" : "No results"
                color: Colors.muted
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Field {
            id: search
            Layout.fillWidth: true
            icon: root.calc ? "󰃬" : root.actionsMode ? "󰘳" : root.mode === "windows" ? "󱂬" : root.mode === "run" ? "󰆍" : "󰍉"
            placeholderText: root.mode === "run" ? "Command…" : root.mode === "windows" ? "Search windows…" : "Search apps   ·   = calculate   ·   > actions"
            focus: true
            Component.onCompleted: forceActiveFocus()
            onAccepted: root.launch(list.currentIndex)
            // Selection wraps around at both ends (the list runs bottom-to-top).
            Keys.onUpPressed: if (list.count > 0) list.currentIndex = (list.currentIndex + 1) % list.count
            Keys.onDownPressed: if (list.count > 0) list.currentIndex = (list.currentIndex - 1 + list.count) % list.count
            Keys.onTabPressed: {
                const modes = ["launcher", "windows", "run"];
                ShellState.launcher = modes[(modes.indexOf(root.mode) + 1) % modes.length];
            }
            Keys.onEscapePressed: ShellState.close()
        }
        Repeater {
            model: [
                {
                    mode: "launcher",
                    icon: "󰀻",
                    tip: "Applications"
                },
                {
                    mode: "windows",
                    icon: "󱂬",
                    tip: "Windows"
                },
                {
                    mode: "run",
                    icon: "󰆍",
                    tip: "Run command"
                }
            ]
            IconButton {
                required property var modelData
                implicitWidth: 44
                implicitHeight: 44
                icon: modelData.icon
                checked: root.mode === modelData.mode
                tooltip: modelData.tip + " · Tab"
                onClicked: {
                    ShellState.launcher = modelData.mode;
                    search.forceActiveFocus();
                }
            }
        }
    }
}
