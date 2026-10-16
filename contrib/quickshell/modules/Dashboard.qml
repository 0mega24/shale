pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Widgets
import Quickshell.Services.UPower
import "../components"
import "../services"
import ".."

ColumnLayout {
    id: root
    spacing: 12
    width: 780
    Component.onCompleted: SystemStats.users++
    Component.onDestruction: SystemStats.users--

    SystemClock {
        id: clock
        precision: SystemClock.Seconds
    }

    component Card: Rectangle {
        radius: Style.radiusLarge
        color: Colors.surface
    }
    component Stat: ColumnLayout {
        property string label
        property string value
        spacing: 0
        ShellText {
            text: parent.value
            font.weight: Font.DemiBold
        }
        ShellText {
            text: parent.label
            color: Colors.muted
            font.pixelSize: Style.fontSmall
        }
    }
    readonly property int tab: ShellState.dashTab
    readonly property var tabs: [
        {
            icon: "󰕮",
            name: "Overview"
        },
        {
            icon: "󰍛",
            name: "System"
        },
        {
            icon: "󰋊",
            name: "Storage"
        },
        {
            icon: "󰢮",
            name: "Graphics"
        },
        {
            icon: "list_alt",
            name: "Processes"
        }
    ]

    // Tabs: the pill slides between them and the drawer morphs to each
    // tab's height. Scroll over the bar to switch.
    Rectangle {
        Layout.alignment: Qt.AlignHCenter
        implicitWidth: tabRow.implicitWidth + 8
        implicitHeight: 40
        radius: 20
        color: Colors.surface
        Rectangle {
            // count is a dependency so this re-evaluates once the tabs exist.
            readonly property Item current: tabRepeater.count > 0 ? tabRepeater.itemAt(root.tab) : null
            x: 4 + (current?.x ?? 0)
            y: 4
            width: current?.width ?? 0
            height: 32
            radius: 16
            color: Colors.accent
            Behavior on x {
                Anim {
                    easing.bezierCurve: Style.spatial
                }
            }
            Behavior on width {
                Anim {}
            }
        }
        Row {
            id: tabRow
            x: 4
            y: 4
            Repeater {
                id: tabRepeater
                model: root.tabs
                Item {
                    id: tabItem
                    required property var modelData
                    required property int index
                    readonly property bool selected: root.tab === index
                    width: tabLabel.implicitWidth + 32
                    height: 32
                    Row {
                        id: tabLabel
                        anchors.centerIn: parent
                        spacing: 8
                        Icon {
                            text: tabItem.modelData.icon
                            size: 16
                            color: tabItem.selected ? Colors.onAccent : Colors.foreground
                        }
                        ShellText {
                            text: tabItem.modelData.name
                            font.weight: Font.Medium
                            color: tabItem.selected ? Colors.onAccent : Colors.foreground
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: ShellState.dashTab = tabItem.index
                    }
                }
            }
        }
        WheelHandler {
            onWheel: e => ShellState.dashTab = Math.max(0, Math.min(root.tabs.length - 1, root.tab + (e.angleDelta.y < 0 ? 1 : -1)))
        }
    }

    RowLayout {
        Layout.fillWidth: true
        visible: root.tab === 0
        spacing: 12

        Card {
            Layout.preferredWidth: 220
            Layout.fillHeight: true
            implicitHeight: 250
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 18
                spacing: 2
                ShellText {
                    text: {
                        const h = clock.hours;
                        return h < 5 ? "Good night" : h < 12 ? "Good morning" : h < 18 ? "Good afternoon" : "Good evening";
                    }
                    color: Colors.muted
                }
                ShellText {
                    text: Quickshell.env("USER")
                    color: Colors.accent
                    font.pixelSize: Style.fontLarge
                    font.weight: Font.DemiBold
                }
                Item {
                    Layout.fillHeight: true
                }
                ShellText {
                    text: Qt.formatDateTime(clock.date, Settings.use24Hour ? "HH:mm" : "h:mm")
                    font.pixelSize: 58
                    font.weight: Font.Bold
                    font.letterSpacing: -1
                }
                ShellText {
                    text: Qt.formatDateTime(clock.date, "dddd, d MMMM")
                    color: Colors.muted
                }
                Item {
                    Layout.fillHeight: true
                }
                RowLayout {
                    spacing: 6
                    Icon {
                        text: "󰔟"
                        size: 14
                        color: Colors.muted
                    }
                    ShellText {
                        text: "Up " + SystemStats.formatUptime()
                        color: Colors.muted
                        font.pixelSize: Style.fontSmall
                    }
                }
            }
        }

        Card {
            id: calendar
            Layout.preferredWidth: 270
            Layout.fillHeight: true
            implicitHeight: 250
            property int offset: 0
            // A string only signals when the day changes, so the grid is not
            // rebuilt on every clock tick.
            readonly property string todayKey: clock.date.getFullYear() + "-" + clock.date.getMonth() + "-" + clock.date.getDate()
            // Built from numbers: Qt's JS engine cannot parse date strings
            // like toDateString(), which produced NaN dates.
            readonly property date today: {
                const [y, m, d] = todayKey.split("-").map(Number);
                return new Date(y, m, d);
            }
            readonly property date month: new Date(today.getFullYear(), today.getMonth() + offset, 1)
            readonly property var days: {
                const first = (month.getDay() + 6) % 7;
                const start = new Date(month.getFullYear(), month.getMonth(), 1 - first);
                const out = [];
                for (let i = 0; i < 42; i++) {
                    const d = new Date(start.getFullYear(), start.getMonth(), start.getDate() + i);
                    out.push({
                        day: d.getDate(),
                        inMonth: d.getMonth() === month.getMonth(),
                        today: d.toDateString() === today.toDateString()
                    });
                }
                return out;
            }
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    ShellText {
                        Layout.fillWidth: true
                        Layout.leftMargin: 6
                        text: Qt.formatDate(calendar.month, "MMMM yyyy")
                        font.weight: Font.DemiBold
                    }
                    IconButton {
                        implicitWidth: 28
                        implicitHeight: 28
                        icon: "󰅁"
                        iconSize: 16
                        onClicked: calendar.offset--
                    }
                    IconButton {
                        implicitWidth: 28
                        implicitHeight: 28
                        icon: "󰅂"
                        iconSize: 16
                        onClicked: calendar.offset++
                        onRightClicked: calendar.offset = 0
                    }
                }
                GridLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    columns: 7
                    rowSpacing: 0
                    columnSpacing: 0
                    Repeater {
                        model: ["M", "T", "W", "T", "F", "S", "S"]
                        ShellText {
                            required property string modelData
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: modelData
                            color: Colors.muted
                            font.pixelSize: Style.fontSmall
                            font.weight: Font.DemiBold
                        }
                    }
                    Repeater {
                        model: calendar.days
                        Item {
                            id: dayCell
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            implicitHeight: 26
                            Rectangle {
                                anchors.centerIn: parent
                                width: 26
                                height: 26
                                radius: 13
                                color: dayCell.modelData.today ? Colors.accent : "transparent"
                            }
                            ShellText {
                                anchors.centerIn: parent
                                text: dayCell.modelData.day
                                font.pixelSize: Style.fontSmall + 1
                                font.weight: dayCell.modelData.today ? Font.Bold : Font.Normal
                                color: dayCell.modelData.today ? Colors.onAccent : dayCell.modelData.inMonth ? Colors.foreground : Colors.muted
                                opacity: dayCell.modelData.inMonth ? 1 : 0.5
                            }
                        }
                    }
                }
            }
            WheelHandler {
                onWheel: e => calendar.offset += e.angleDelta.y > 0 ? -1 : 1
            }
        }

        Card {
            id: media
            Layout.fillWidth: true
            Layout.fillHeight: true
            implicitHeight: 250
            readonly property var player: Media.active
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 8
                visible: media.player !== null
                ClippingRectangle {
                    Layout.alignment: Qt.AlignHCenter
                    implicitWidth: 104
                    implicitHeight: 104
                    radius: Style.radius
                    color: Colors.raised
                    Icon {
                        anchors.centerIn: parent
                        visible: art.status !== Image.Ready
                        text: "󰎆"
                        size: 40
                        color: Colors.muted
                    }
                    Image {
                        id: art
                        anchors.fill: parent
                        source: Media.art
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        sourceSize.width: 208
                        sourceSize.height: 208
                    }
                }
                ShellText {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: Media.title || "Unknown title"
                    font.weight: Font.DemiBold
                }
                ShellText {
                    Layout.fillWidth: true
                    Layout.topMargin: -6
                    horizontalAlignment: Text.AlignHCenter
                    text: Media.artist || media.player?.identity || ""
                    color: Colors.muted
                    font.pixelSize: Style.fontSmall + 1
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 4
                    radius: 2
                    color: Colors.raised
                    visible: (media.player?.lengthSupported ?? false) && media.player.length > 0
                    Rectangle {
                        height: parent.height
                        radius: 2
                        width: parent.width * Math.min(1, (media.player?.position ?? 0) / Math.max(1, media.player?.length ?? 1))
                        color: Colors.accent
                    }
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -6
                        enabled: media.player?.canSeek ?? false
                        onClicked: e => media.player.position = media.player.length * e.x / width
                    }
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 8
                    IconButton {
                        icon: "󰒮"
                        enabled: media.player?.canGoPrevious ?? false
                        onClicked: media.player.previous()
                    }
                    IconButton {
                        implicitWidth: 52
                        icon: Media.playing ? "󰏤" : "󰐊"
                        iconSize: 22
                        checked: true
                        enabled: media.player?.canTogglePlaying ?? false
                        onClicked: media.player.togglePlaying()
                    }
                    IconButton {
                        icon: "󰒭"
                        enabled: media.player?.canGoNext ?? false
                        onClicked: media.player.next()
                    }
                }
            }
            ColumnLayout {
                anchors.centerIn: parent
                visible: media.player === null
                Icon {
                    Layout.alignment: Qt.AlignHCenter
                    text: "󰝛"
                    size: 40
                    color: Colors.muted
                }
                ShellText {
                    text: "Nothing playing"
                    color: Colors.muted
                }
            }
            IconButton {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 6
                implicitWidth: 28
                implicitHeight: 28
                visible: Media.players.length > 1
                icon: "󰒝"
                iconSize: 14
                tooltip: "Next player"
                onClicked: {
                    const list = Media.players;
                    Media.manual = list[(list.indexOf(Media.active) + 1) % list.length];
                }
            }
        }
    }

    Card {
        Layout.fillWidth: true
        visible: root.tab === 1
        implicitHeight: 128
        RowLayout {
            anchors.fill: parent
            anchors.margins: 14
            Item { Layout.fillWidth: true }
            Gauge {
                value: SystemStats.cpu / 100
                icon: "󰍛"
                label: Math.round(SystemStats.cpu) + "%"
                caption: "CPU"
            }
            Item { Layout.fillWidth: true }
            Gauge {
                value: SystemStats.gpu / 100
                icon: "󰢮"
                label: Math.round(SystemStats.gpu) + "%"
                caption: "GPU"
            }
            Item { Layout.fillWidth: true }
            Gauge {
                value: SystemStats.memPercent
                icon: "󰘚"
                label: SystemStats.memUsed.toFixed(1) + "G"
                caption: "Memory"
            }
            Item { Layout.fillWidth: true }
            Gauge {
                value: SystemStats.temp / 100
                icon: "󰔏"
                label: Math.round(SystemStats.temp) + "°"
                caption: "Temp"
            }
            Item { Layout.fillWidth: true }
            Gauge {
                value: SystemStats.diskPercent
                icon: "󰋊"
                label: Math.round(SystemStats.diskPercent * 100) + "%"
                caption: "Disk"
            }
            Item { Layout.fillWidth: true }
            Gauge {
                visible: UPower.displayDevice.isPresent
                value: UPower.displayDevice.percentage
                icon: UPower.displayDevice.state === UPowerDeviceState.Charging ? "󰂄" : "󰁹"
                label: Math.round(UPower.displayDevice.percentage * 100) + "%"
                caption: {
                    const d = UPower.displayDevice;
                    const secs = d.state === UPowerDeviceState.Charging ? d.timeToFull : d.timeToEmpty;
                    if (!secs)
                        return "Battery";
                    return Math.floor(secs / 3600) + "h " + Math.floor(secs % 3600 / 60) + "m";
                }
            }
            Item { Layout.fillWidth: true }
        }
    }
    // System: CPU and memory history side by side.
    RowLayout {
        Layout.fillWidth: true
        visible: root.tab === 1
        spacing: 12
        Repeater {
            model: [
                {
                    icon: "󰍛",
                    name: "Processor",
                    detail: () => Math.round(SystemStats.cpu) + "% · " + Math.round(SystemStats.temp) + "°C",
                    values: () => SystemStats.cpuHistory
                },
                {
                    icon: "󰘚",
                    name: "Memory",
                    detail: () => SystemStats.memUsed.toFixed(1) + " / " + SystemStats.memTotal.toFixed(1) + " GB",
                    values: () => SystemStats.memHistory
                }
            ]
            Card {
                id: history
                required property var modelData
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                implicitHeight: 170
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 10
                    RowLayout {
                        Icon {
                            text: history.modelData.icon
                            size: 18
                            color: Colors.accent
                        }
                        ShellText {
                            Layout.fillWidth: true
                            text: history.modelData.name
                            font.weight: Font.DemiBold
                        }
                        ShellText {
                            text: history.modelData.detail()
                            color: Colors.muted
                            font.pixelSize: Style.fontSmall
                            font.family: Style.monoFont
                        }
                    }
                    Sparkline {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        values: history.modelData.values()
                    }
                }
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: root.tab === 3
        spacing: 12
        Card {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            implicitHeight: 280
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10
                RowLayout {
                    Icon {
                        text: "󰢮"
                        size: 18
                        color: Colors.accent
                    }
                    ShellText {
                        Layout.fillWidth: true
                        text: "Graphics"
                        font.weight: Font.DemiBold
                    }
                    ShellText {
                        text: SystemStats.gpuFreq > 0 ? SystemStats.gpuFreq + " / " + SystemStats.gpuMaxFreq + " MHz" : "idle"
                        color: Colors.muted
                        font.pixelSize: Style.fontSmall
                        font.family: Style.monoFont
                    }
                }
                RowLayout {
                    spacing: 24
                    Stat {
                        label: "Render"
                        value: SystemStats.gpu.toFixed(1) + "%"
                    }
                    Stat {
                        label: "Video"
                        value: SystemStats.gpuVideo.toFixed(1) + "%"
                    }
                }
                Sparkline {
                    Layout.fillWidth: true
                    implicitHeight: 54
                    values: SystemStats.gpuHistory
                }
                ShellText {
                    text: "Render time by process"
                    color: Colors.muted
                    font.pixelSize: Style.fontSmall
                    font.weight: Font.DemiBold
                }
                // Keyed by row index (not by the array, which is replaced
                // every sample), so rows persist and only their bars animate.
                Repeater {
                    model: Math.min(4, SystemStats.gpuClients.length)
                    RowLayout {
                        id: client
                        required property int index
                        readonly property var modelData: SystemStats.gpuClients[index] ?? {
                            name: "",
                            pct: 0
                        }
                        Layout.fillWidth: true
                        spacing: 8
                        ShellText {
                            Layout.preferredWidth: 110
                            text: client.modelData.name
                            font.pixelSize: Style.fontSmall + 1
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 6
                            radius: 3
                            color: Colors.raised
                            Rectangle {
                                width: parent.width * Math.min(1, client.modelData.pct / Math.max(1, SystemStats.gpu))
                                height: parent.height
                                radius: 3
                                color: Colors.accent
                                Behavior on width {
                                    Anim {}
                                }
                            }
                        }
                        ShellText {
                            Layout.preferredWidth: 44
                            horizontalAlignment: Text.AlignRight
                            text: client.modelData.pct.toFixed(1) + "%"
                            color: Colors.muted
                            font.pixelSize: Style.fontSmall
                            font.family: Style.monoFont
                        }
                    }
                }
                Item {
                    Layout.fillHeight: true
                }
            }
        }
        Card {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            implicitHeight: 280
            readonly property var s: SystemStats.shale
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10
                RowLayout {
                    Icon {
                        text: "󰨇"
                        size: 18
                        color: Colors.accent
                    }
                    ShellText {
                        Layout.fillWidth: true
                        text: "Shale compositor"
                        font.weight: Font.DemiBold
                    }
                    ShellText {
                        text: SystemStats.shale ? SystemStats.shale.renderer + " · scenefx " + SystemStats.shale.scenefx : "unreachable"
                        color: Colors.muted
                        font.pixelSize: Style.fontSmall
                        font.family: Style.monoFont
                    }
                }
                GridLayout {
                    id: shaleGrid
                    readonly property var s: SystemStats.shale
                    columns: 4
                    columnSpacing: 22
                    rowSpacing: 8
                    Stat {
                        label: "Frames / s"
                        value: (shaleGrid.s?.fps ?? 0).toFixed(1)
                    }
                    Stat {
                        label: "Commit avg"
                        value: (shaleGrid.s?.commitAvg ?? 0).toFixed(2) + " ms"
                    }
                    Stat {
                        label: "Commit max"
                        value: (shaleGrid.s?.commitMax ?? 0).toFixed(1) + " ms"
                    }
                    Stat {
                        label: "Blur layers"
                        value: shaleGrid.s?.blurNodes ?? 0
                    }
                    Stat {
                        label: "Windows"
                        value: (shaleGrid.s?.visible ?? 0) + " / " + (shaleGrid.s?.windows ?? 0)
                    }
                    Stat {
                        label: "Blur"
                        value: shaleGrid.s?.blur ? "on · " + shaleGrid.s.blurStrength : "off"
                    }
                    Stat {
                        label: "Corners"
                        value: (shaleGrid.s?.corner ?? 0) + " px"
                    }
                    Stat {
                        label: "Animations"
                        value: shaleGrid.s?.animations ? "on" : "off"
                    }
                }
                ShellText {
                    text: "Frame rate"
                    color: Colors.muted
                    font.pixelSize: Style.fontSmall
                    font.weight: Font.DemiBold
                }
                Sparkline {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    values: SystemStats.fpsHistory
                    max: 60
                }
            }
        }
    }

    // Storage: every real mount, two per row.
    Card {
        Layout.fillWidth: true
        visible: root.tab === 2 && SystemStats.mounts.length > 0
        implicitHeight: storage.implicitHeight + 32
        ColumnLayout {
            id: storage
            anchors.fill: parent
            anchors.margins: 16
            spacing: 12
            RowLayout {
                Icon {
                    text: "󰋊"
                    size: 18
                    color: Colors.accent
                }
                ShellText {
                    Layout.fillWidth: true
                    text: "Storage"
                    font.weight: Font.DemiBold
                }
                ShellText {
                    readonly property real used: SystemStats.mounts.reduce((a, m) => a + m.used, 0)
                    readonly property real total: SystemStats.mounts.reduce((a, m) => a + m.total, 0)
                    text: used.toFixed(0) + " / " + total.toFixed(0) + " GB across " + SystemStats.mounts.length + " mounts"
                    color: Colors.muted
                    font.pixelSize: Style.fontSmall
                    font.family: Style.monoFont
                }
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 24
                rowSpacing: 12
                Repeater {
                    model: SystemStats.mounts.length
                    ColumnLayout {
                        id: mount
                        required property int index
                        readonly property var modelData: SystemStats.mounts[index] ?? {
                            mount: "",
                            fs: "",
                            used: 0,
                            total: 1
                        }
                        readonly property real pct: modelData.used / Math.max(0.001, modelData.total)
                        readonly property color tint: pct >= 0.9 ? Colors.red : pct >= 0.75 ? Colors.yellow : Colors.accent
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        spacing: 5
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            ShellText {
                                text: mount.modelData.mount
                                font.weight: Font.DemiBold
                                font.family: Style.monoFont
                                font.pixelSize: Style.fontSmall + 1
                            }
                            ShellText {
                                Layout.fillWidth: true
                                text: mount.modelData.fs
                                color: Colors.muted
                                font.pixelSize: Style.fontSmall
                            }
                            ShellText {
                                text: Math.round(mount.pct * 100) + "%"
                                color: mount.tint
                                font.weight: Font.DemiBold
                                font.pixelSize: Style.fontSmall + 1
                            }
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 8
                            radius: 4
                            color: Colors.raised
                            Rectangle {
                                width: parent.width * Math.min(1, mount.pct)
                                height: parent.height
                                radius: 4
                                color: mount.tint
                                Behavior on width {
                                    Anim {}
                                }
                            }
                        }
                        ShellText {
                            text: mount.modelData.used.toFixed(1) + " of " + mount.modelData.total.toFixed(1) + " GB · " + (mount.modelData.total - mount.modelData.used).toFixed(1) + " GB free"
                            color: Colors.muted
                            font.pixelSize: Style.fontSmall
                            font.family: Style.monoFont
                        }
                    }
                }
            }
        }
    }

    // Processes: top-style list, sortable by CPU or memory.
    Card {
        id: procCard
        Layout.fillWidth: true
        visible: root.tab === 4
        implicitHeight: procColumn.implicitHeight + 32
        property bool byMem: false
        readonly property var rows: (byMem ? SystemStats.processes.byMem : SystemStats.processes.byCpu) ?? []
        // Bars are relative to the busiest listed process; labels stay exact.
        readonly property real maxCpu: Math.max(1, ...rows.map(r => r.cpu))
        readonly property real maxMem: Math.max(1, ...rows.map(r => r.mem))
        // Shared column widths so headers and rows line up.
        readonly property int pidWidth: 56
        readonly property int valueWidth: 64
        readonly property int gap: 14

        component Bar: Rectangle {
            property real fraction: 0
            property color tint: Colors.accent
            implicitHeight: 6
            radius: 3
            color: Colors.raised
            Rectangle {
                width: parent.width * Math.max(0, Math.min(1, parent.fraction))
                height: parent.height
                radius: 3
                color: parent.tint
                Behavior on width {
                    Anim {}
                }
            }
        }
        component Head: ShellText {
            color: Colors.muted
            font.pixelSize: Style.fontSmall
            font.weight: Font.DemiBold
        }
        component Mono: ShellText {
            font.family: Style.monoFont
            font.pixelSize: Style.fontSmall
        }

        ColumnLayout {
            id: procColumn
            anchors.fill: parent
            anchors.margins: 16
            spacing: 4
            RowLayout {
                Layout.fillWidth: true
                Layout.bottomMargin: 6
                Icon {
                    name: "list_alt"
                    size: 18
                    color: Colors.accent
                }
                ShellText {
                    Layout.fillWidth: true
                    text: "Processes"
                    font.weight: Font.DemiBold
                }
                ShellText {
                    text: (SystemStats.processes.count ?? 0) + " running · CPU % of one core"
                    color: Colors.muted
                    font.pixelSize: Style.fontSmall
                }
                Repeater {
                    model: [["CPU", false], ["Memory", true]]
                    ActionButton {
                        required property var modelData
                        implicitHeight: 28
                        fontSize: Style.fontSmall
                        text: modelData[0]
                        selected: procCard.byMem === modelData[1]
                        onClicked: procCard.byMem = modelData[1]
                    }
                }
            }
            // Columns: name | pid | cpu bar + value | memory bar + value.
            // Name and the two bar columns share the free width equally.
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 8
                Layout.rightMargin: 8
                spacing: procCard.gap
                Head {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    text: "Name"
                }
                Head {
                    Layout.preferredWidth: procCard.pidWidth
                    horizontalAlignment: Text.AlignRight
                    text: "PID"
                }
                Head {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    text: "CPU"
                    color: procCard.byMem ? Colors.muted : Colors.accent
                }
                Item {
                    Layout.preferredWidth: procCard.valueWidth
                }
                Head {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    text: "Memory"
                    color: procCard.byMem ? Colors.accent : Colors.muted
                }
                Item {
                    Layout.preferredWidth: procCard.valueWidth
                }
            }
            // Rows keyed by position: updates change values in place.
            Repeater {
                model: 12
                Rectangle {
                    id: proc
                    required property int index
                    readonly property var row: procCard.rows[index] ?? null
                    Layout.fillWidth: true
                    implicitHeight: 30
                    radius: 8
                    color: index % 2 ? "transparent" : Colors.alpha(Colors.raised, 0.5)
                    visible: row !== null
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: procCard.gap
                        ShellText {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            text: proc.row?.name ?? ""
                            font.pixelSize: Style.fontSmall + 1
                        }
                        Mono {
                            Layout.preferredWidth: procCard.pidWidth
                            horizontalAlignment: Text.AlignRight
                            text: proc.row?.pid ?? ""
                            color: Colors.muted
                        }
                        Bar {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            fraction: (proc.row?.cpu ?? 0) / procCard.maxCpu
                            tint: (proc.row?.cpu ?? 0) >= 80 ? Colors.red : Colors.accent
                        }
                        Mono {
                            Layout.preferredWidth: procCard.valueWidth
                            horizontalAlignment: Text.AlignRight
                            text: (proc.row?.cpu ?? 0).toFixed(1) + "%"
                        }
                        Bar {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            fraction: (proc.row?.mem ?? 0) / procCard.maxMem
                        }
                        Mono {
                            Layout.preferredWidth: procCard.valueWidth
                            horizontalAlignment: Text.AlignRight
                            readonly property real mb: proc.row?.mem ?? 0
                            text: mb >= 1024 ? (mb / 1024).toFixed(2) + " GB" : mb.toFixed(0) + " MB"
                        }
                    }
                }
            }
        }
    }
}
