pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import Quickshell.Wayland
import "../components"
import "../services"
import ".."

// One shell per screen. Spacers reserve room for the bar and frame.
// Outside the bar and indicators, clicks reach windows unless a panel is open.
Scope {
    id: scope
    required property var modelData
    readonly property var screen: modelData
    readonly property var content: Shale.contentFor(screen)

    component Spacer: PanelWindow {
        screen: scope.screen
        color: "transparent"
        exclusionMode: ExclusionMode.Normal
        mask: Region {}
        WlrLayershell.namespace: "quickshell-spacer"
        WlrLayershell.layer: WlrLayer.Bottom
    }
    Spacer {
        anchors {
            top: true
            left: true
            right: true
        }
        implicitHeight: Style.barHeight
        exclusiveZone: Style.barHeight
    }
    Spacer {
        visible: Style.frame > 0
        anchors {
            left: true
            top: true
            bottom: true
        }
        implicitWidth: Style.frame
        exclusiveZone: Style.frame
    }
    Spacer {
        visible: Style.frame > 0
        anchors {
            right: true
            top: true
            bottom: true
        }
        implicitWidth: Style.frame
        exclusiveZone: Style.frame
    }
    Spacer {
        visible: Style.frame > 0
        anchors {
            bottom: true
            left: true
            right: true
        }
        implicitHeight: Style.frame
        exclusiveZone: Style.frame
    }

    // Drop shadow on its own surface: Shale blurs behind every visible pixel
    // of the shell surface, so a shadow drawn there smears the blur past the
    // panels. This surface has a no-blur rule, and it draws only outside the
    // panel shapes, so sitting on the Overlay layer it never covers panels.
    PanelWindow {
        screen: scope.screen
        anchors {
            top: true
            bottom: true
            left: true
            right: true
        }
        color: "transparent"
        exclusionMode: ExclusionMode.Ignore
        mask: Region {}
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.namespace: "quickshell-shadow"
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
        Background {
            anchors.fill: parent
            visible: Settings.shadows
            shadowOnly: true
            drawers: [popout, launcher, osd, toasts]
        }
    }

    // A separate input surface keeps outside-click dismissal working when
    // the painted shell surface is shorter than the screen.
    PanelWindow {
        screen: scope.screen
        anchors { top: true; bottom: true; left: true; right: true }
        visible: win.interactive
        color: "transparent"
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell-input-catcher"
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
        MouseArea {
            anchors.fill: parent
            onClicked: if (!win.polkitHere) ShellState.close()
        }
    }

    // Dashboard backdrop: a bounded native surface keeps live blur away
    // from the transparent desktop around the panel.
    PanelWindow {
        id: dashboardBackgroundWindow
        screen: scope.screen
        anchors { top: true; left: true }
        readonly property int originX: Math.max(0, Math.floor(popout.x - Style.rounding))
        margins.left: originX
        margins.top: Math.round(popout.y)
        implicitWidth: Math.max(1, Math.min(scope.content.width - originX,
            Math.ceil(popout.x + popout.width + Style.rounding - originX)))
        implicitHeight: Math.max(1, Math.ceil(popout.height))
        visible: Style.frame === 0 && stack.detachedDashboard && stack.shown === "dashboard" && popout.visible
        color: "transparent"
        exclusionMode: ExclusionMode.Ignore
        mask: Region {}
        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell-dashboard-background"
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
        Background {
            x: -dashboardBackgroundWindow.originX
            y: -popout.y
            width: scope.content.width
            height: scope.content.height
            drawers: [popout]
        }
    }

    // Graphs redraw continuously. Keep their pixels off the full-screen
    // blurred shell surface so content updates damage only this small window.
    PanelWindow {
        id: dashboardWindow
        screen: scope.screen
        anchors { top: true; left: true }
        margins.left: Math.round(popout.x)
        margins.top: Math.round(popout.y)
        implicitWidth: Math.max(1, Math.ceil(popout.width))
        implicitHeight: Math.max(1, Math.ceil(popout.height))
        visible: stack.detachedDashboard && stack.shown === "dashboard" && popout.visible && dashboardLoader.item !== null
        color: "transparent"
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.namespace: "quickshell-dashboard-content"
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
        mask: Region { item: dashboardLoader.item }
        Item {
            anchors.fill: parent
            clip: true
            Loader {
                id: dashboardLoader
                active: stack.detachedDashboard && (win.page === "dashboard" || (stack.shown === "dashboard" && popout.visible))
                source: "Dashboard.qml"
                x: (popout.width - stack.implicitWidth) / 2 + stack.pad
                y: popout.depth - stack.implicitHeight + stack.pad
                opacity: Math.max(0, Math.min(1, popout.progress * 1.6 - 0.4))
            }
        }
    }

    PanelWindow {
        id: win
        screen: scope.screen
        anchors {
            top: true
            left: true
            right: true
        }
        // Keep layout coordinates screen-sized, but allocate pixels only down
        // to the lowest visible panel. Transparent desktop space needs no blur.
        implicitHeight: {
            if (Style.frame > 0)
                return scope.content.height;
            let bottom = Style.barHeight;
            for (const drawer of [popout, launcher, osd, toasts]) {
                if (drawer === popout && stack.detachedDashboard && stack.shown === "dashboard")
                    continue;
                if (drawer.visible)
                    bottom = Math.max(bottom, drawer.y + drawer.height);
            }
            return Math.min(scope.content.height, Math.max(1, Math.ceil(bottom)));
        }
        color: "transparent"
        exclusionMode: ExclusionMode.Ignore
        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell-shell"
        WlrLayershell.keyboardFocus: interactive ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None

        readonly property bool here: ShellState.sameScreen(ShellState.activeScreen, scope.screen)
        readonly property bool polkitHere: (ShellState.polkit?.isActive ?? false) && ShellState.sameScreen(scope.screen, ShellState.screenOr(null))
        readonly property string page: polkitHere ? "polkit" : here ? ShellState.page : ""
        readonly property bool interactive: page !== "" || (here && ShellState.launcher !== "")
        readonly property bool primary: ShellState.sameScreen(scope.screen, ShellState.screenOr(null))

        mask: Region {
            item: win.interactive ? everything : bar
            Region {
                item: toasts.visible ? toasts : null
            }
            Region {
                item: osd.visible ? osd : null
            }
        }

        IdleInhibitor {
            window: win
            enabled: ShellState.caffeine && win.primary
        }

        Item {
            id: everything
            width: win.width
            height: scope.content.height
            focus: true
            Keys.onEscapePressed: {
                if (win.polkitHere)
                    ShellState.polkit.flow?.cancelAuthenticationRequest();
                else
                    ShellState.close();
            }
            // Panel navigation:
            //   Tab / Shift+Tab, Left / Right, 1-5   dashboard tabs
            //   Ctrl+Tab / Ctrl+Shift+Tab            next / previous bar panel
            //   Backspace                            back to quick settings
            Keys.onPressed: event => {
                const page = win.page;
                const ctrl = event.modifiers & Qt.ControlModifier;
                const back = event.key === Qt.Key_Backtab || (event.modifiers & Qt.ShiftModifier);
                if (ctrl && (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab)) {
                    const panels = ["dashboard", "controls", "notifications", "session"];
                    const i = panels.indexOf(page);
                    ShellState.page = panels[(Math.max(0, i) + (back ? panels.length - 1 : 1)) % panels.length];
                    ShellState.anchorX = -1;
                } else if (page === "dashboard") {
                    const tabs = 5;
                    if (event.key === Qt.Key_Tab || event.key === Qt.Key_Right)
                        ShellState.dashTab = (ShellState.dashTab + 1) % tabs;
                    else if (event.key === Qt.Key_Backtab || event.key === Qt.Key_Left)
                        ShellState.dashTab = (ShellState.dashTab + tabs - 1) % tabs;
                    else if (event.key >= Qt.Key_1 && event.key < Qt.Key_1 + tabs)
                        ShellState.dashTab = event.key - Qt.Key_1;
                    else
                        return;
                } else if (event.key === Qt.Key_Backspace && ["network", "bluetooth", "audio", "appearance"].includes(page)) {
                    ShellState.page = "controls";
                } else {
                    return;
                }
                event.accepted = true;
            }
            // Pages without text input hand keyboard focus back to the panel.
            Connections {
                target: win
                function onPageChanged() {
                    if (["dashboard", "controls", "notifications", "tray", "audio", "bluetooth"].includes(win.page))
                        everything.forceActiveFocus();
                }
            }

            MouseArea {
                anchors.fill: parent
                enabled: win.interactive
                onClicked: {
                    if (!win.polkitHere)
                        ShellState.close();
                }
            }

            Background {
                anchors.fill: parent
                drawers: [popout, launcher, osd, toasts]
            }

            Bar {
                id: bar
                width: parent.width
                height: Style.barHeight
                screen: scope.screen
            }

            Drawer {
                id: popout
                edge: "top"
                edgePosition: Style.barHeight
                minPosition: Style.frame
                maxPosition: win.width - Style.frame
                shown: win.page !== ""
                anchorCenter: {
                    if (win.page === "polkit" || win.page === "appearance")
                        return -1;
                    if (ShellState.anchorX >= 0)
                        return ShellState.anchorX;
                    return ["dashboard"].includes(win.page) ? -1 : maxPosition;
                }
                contentLength: stack.implicitWidth
                contentDepth: stack.implicitHeight
                PopoutStack {
                    id: stack
                    detachedDashboard: true
                    dashboardItem: dashboardLoader.item
                    page: win.page
                    screen: scope.screen
                }
            }

            Drawer {
                id: launcher
                edge: "bottom"
                edgePosition: scope.content.height - Style.frame
                minPosition: Style.frame
                maxPosition: win.width - Style.frame
                shown: win.here && ShellState.launcher !== ""
                contentLength: launcherContent.implicitWidth
                contentDepth: launcherContent.implicitHeight
                Item {
                    id: launcherContent
                    implicitWidth: launcherLoader.item?.width ?? 640
                    implicitHeight: launcherLoader.item?.implicitHeight ?? 400
                    Loader {
                        id: launcherLoader
                        active: launcher.shown || launcher.visible
                        source: "Launcher.qml"
                    }
                }
            }

            Drawer {
                id: osd
                edge: "right"
                edgePosition: win.width - Style.frame
                minPosition: Style.barHeight
                maxPosition: scope.content.height - Style.frame
                shown: osdTimer.running && win.primary && !win.interactive
                contentLength: osdContent.implicitHeight
                contentDepth: osdContent.implicitWidth
                Osd {
                    id: osdContent
                }
                Timer {
                    id: osdTimer
                    interval: 1600
                }
                Connections {
                    target: ShellState
                    function onOsdSerialChanged() {
                        osdTimer.restart();
                    }
                }
            }

            Drawer {
                id: toasts
                edge: "top"
                edgePosition: Style.barHeight
                minPosition: Style.frame
                maxPosition: win.width - Style.frame
                anchorCenter: maxPosition
                shown: Notifs.toasts.length > 0 && win.primary && !win.interactive
                contentLength: toastList.implicitWidth
                contentDepth: toastList.implicitHeight
                Toasts {
                    id: toastList
                }
            }
        }
    }
}
