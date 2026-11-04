"""Shale project tour. Written forms are also used for soft subtitles.

Source snapshot: 2026-11-03, HEAD 55cd8bb plus existing local changes.
This is a source walkthrough, not a recording of a running desktop.
"""

import re

# Each section has three visual beats, in exactly this playback order.
SECTIONS = [
    ("Shale, from policy to pixels", "What this tour covers", [
        ("intro_purpose", "Shale is a BSP tiling Wayland compositor. It decides where windows live, who receives input, and what reaches each display. We'll follow those decisions from configuration and commands through the window tree to the rendered desktop."),
        ("intro_scope", "The project also includes shalec, a command-line client, plus a contributed Quickshell desktop. We'll cover the core, these companion tools, the test strategy, and the work still needed before a release."),
        ("intro_snapshot", "This tour describes the checkout reviewed on November third, twenty twenty-six. It includes uncommitted changes. Diagrams explain the source; they don't prove that a particular hardware setup works."),
    ]),
    ("The repository map", "Where to start reading", [
        ("map_core", "Start with src for the compositor and shalec for the client. Most policy lives in one compositor process, so input, layout, protocol handling and rendering must cooperate without blocking its event loop."),
        ("map_support", "The test directory contains unit fixtures, protocol clients and isolated session contracts. Contrib holds configuration, session integration and the desktop shell. Scripts maintain coverage checks and generated reference material."),
        ("map_docs", "The wiki master record owns the project's plan and release gates. Reference pages explain interfaces, while archived plans preserve history. Read those dates carefully: a historical test result doesn't describe every later local edit."),
    ]),
    ("The architecture boundary", "Shale chooses policy", [
        ("arch_clients", "Applications communicate through Wayland, or through Xwayland for X11 applications. Shale translates client lifecycle and state requests into its own window and workspace policy. The command socket provides another route into that policy."),
        ("arch_foundation", "wlroots supplies backend, device and protocol machinery. SceneFX supplies the scene graph and effects renderer. Shale owns arrangement, focus and scene policy; it doesn't need to reinvent the entire display stack."),
        ("arch_versions", "The build targets wlroots 0.20 and SceneFX 0.5. Because different SceneFX snapshots share a version string, Meson checks a required public function before accepting an installed library. Otherwise it uses the pinned upstream fallback."),
    ]),
    ("Starting a session", "From executable to event loop", [
        ("start_runtime", "Main creates the display and connects the backend, renderer, scene and protocol managers. Output and input listeners then connect device events to compositor policy. A long-lived event loop keeps those pieces responsive."),
        ("start_config", "Configuration comes from the user's Shale init.lua, then the system configuration, then embedded defaults. Lua supplies bindings, rules, profiles, autostart and idle behavior, so machine choices don't have to be compiled into C."),
        ("start_environment", "The repository installs a session launcher, a desktop session entry and portal configuration. Environment setup matters because portals and activated applications must connect to the right Wayland session. Fresh-login acceptance is still a separate release check."),
    ]),
    ("The window tree", "A spatial data model", [
        ("tree_split", "A BSP split divides one rectangle into two children. Repeating that operation produces a tree whose leaves hold windows or reserved space. Changing a split ratio changes the available geometry below it."),
        ("tree_operations", "Focus, insertion, swaps and rotation act on that tree rather than on independent screen coordinates. Monocle, floating and fullscreen behavior add policy around the same managed windows. History helps preserve useful navigation."),
        ("tree_scene", "The tree's geometry ultimately updates scene nodes and client configuration. Layout policy and client buffer timing are different concerns: the master record still calls for a stronger committed and pending geometry boundary."),
    ]),
    ("Outputs and workspace groups", "Physical outputs, logical workspaces", [
        ("outputs_rings", "Each logical monitor has its own desktops and active desktop. Monitor profiles match identities and control mode, position, scale and transform. Workspace groups coordinate desktop choices across named roles."),
        ("outputs_migration", "Unplugging a monitor also changes ownership of desktops and windows. Migration and role-collapse policy must keep windows reachable and focus predictable. The master record keeps reconnect and floating-window acceptance open."),
        ("outputs_mirror", "The local mirror implementation copies a source output's committed buffer to another powered output. A mirror leaves the logical workspace layout. During locking it stays black until a covered source frame is safe to show."),
    ]),
    ("Commands and events", "A command crosses the policy boundary", [
        ("ipc_request", "Consider shalec node -f west. The client sends the command arguments over a Unix socket. The server frames the request, parses the subject and options, then resolves the requested target."),
        ("ipc_dispatch", "Dispatch applies the operation to compositor state and returns a status and optional payload. Query commands expose state, while subscriptions let shell components follow changes without repeatedly rebuilding their view from scratch."),
        ("ipc_debt", "That socket shares the compositor's responsiveness budget. The master record still tracks slow-client handling, framing and JSON correctness as debt. Documented command coverage is useful, but it doesn't establish resilience under malformed or backpressured traffic."),
    ]),
    ("Lua, bindings and input", "Configuration becomes behavior", [
        ("input_lua", "Lua declarations are staged before application. That structure helps prevent a script failure from immediately replacing live configuration, but the master record still requires complete semantic validation and atomic reload behavior."),
        ("input_seat", "Input code routes keyboard, pointer, touch and tablet activity through seat and focus policy. Native bindings handle chords, chains and repeat. Application keyboard repeat is a distinct concern from repeating compositor commands."),
        ("input_move", "The local keyboard move feature reuses tiled drag and drop. One direction chooses a target, another chooses a drop zone, and the preview shows the result before committing. Sharing that drop path helps align keyboard and pointer behavior."),
    ]),
    ("Window lifecycle and policy", "Applications are more than rectangles", [
        ("windows_clients", "Surface and Xwayland code bridge different client types into managed windows. A close request is not the same event as destruction: applications may still need an unsaved-work dialog, so lifetime handling must respect the actual client lifecycle."),
        ("windows_policy", "Rules apply placement and effects to matching applications. Named scratchpads provide windows that can be brought into view on demand. Layer-shell surfaces add panels and backgrounds with their own arrangement and focus policy."),
        ("windows_protocols", "Supporting a desktop also means clipboard transfers, drag and drop, activation, text input, input methods and pointer constraints. The protocol catalogue records implementations and evidence separately from remaining application and hardware acceptance."),
    ]),
    ("Rendering and effects", "Correct pixels before optimization", [
        ("render_scene", "Shale updates retained scene nodes, then SceneFX renders their composition for each output. Animation changes the presentation over time. The current local effects adapter combines client alpha with compositor opacity and crops content through public APIs."),
        ("render_blur", "The local checkout removes the old patched SceneFX extensions and custom live-blur cache. Visible blur triggers full redraws to avoid stale pixels in the upstream partial blur path. Idle outputs remain idle, and outputs without blur keep partial redraws."),
        ("render_limits", "That choice favors visual correctness at a potential GPU cost. The README also records a rounded-corner limitation for partially covering child surfaces. Differential render fixtures help detect stale pixels, while real hardware measurements still determine practical performance."),
    ]),
    ("Overview and navigation", "Previewing without relaying out clients", [
        ("overview_modes", "Overview includes an Exposé view, a switch filmstrip, a workspace carousel and Activities. Retained client buffers become previews, so inspecting a workspace doesn't require resizing all its live applications into thumbnails."),
        ("overview_input", "Modal input chooses a target and dispatches selection when the interaction closes. EasyMotion provides another spatial navigation path. Selection, live preview refresh and the initiating monitor are explicit acceptance concerns in the master record."),
        ("overview_future", "Native zoom, additional layouts and richer Overview editing remain deferred scope. Their planning documents describe intended behavior, not proof of implementation. Shared snapshot and geometry primitives should be reliable before those features expand."),
    ]),
    ("Lock, idle and capture", "One boundary across several subsystems", [
        ("lock_cover", "When locking begins, compositor-owned covers protect enabled outputs. Acknowledgment waits for covered presentation. Input and normal bindings are restricted, and capture policy must prevent a locked session from exposing ordinary window content."),
        ("lock_death", "If the locker process dies, the session stays locked. Recovery can attach another locker without revealing the desktop. Mirrored outputs, output changes and tablet input also need to obey that same boundary."),
        ("lock_capture", "Output capture and isolated window capture are implemented, and headless lock regressions have recorded evidence. Real lockers, physical hotplug, suspend and portal or PipeWire applications remain separate acceptance work. Idle inhibition must never defeat an explicit lock."),
    ]),
    ("The contributed desktop", "Quickshell turns policy into UI", [
        ("shell_ui", "The contributed Quickshell tree supplies a bar, launcher, panels, notifications and system controls. Its services integrate audio, networking and desktop state. Keeping that user interface outside the compositor separates desktop customization from core window policy."),
        ("shell_integration", "Shell control scripts coordinate startup and IPC actions. The shell reads Shale monitor geometry, including underscan margins, so drawers and screenshot coordinates can follow the compositor's actual content rectangle."),
        ("shell_lock", "The lock screen runs separately from the main shell and authenticates through PAM. Its current background uses a blurred snapshot captured before locking. A proposed live background is documented separately; it should not be mistaken for current behavior."),
    ]),
    ("Tests and project status", "What the evidence actually says", [
        ("status_checks", "On November third, the IPC and user-surface documentation checks passed. Wiki integrity passed too. The generated reference check found 101 IPC entries and 127 configuration keys. These are fresh documentation checks, not a fresh compositor test run."),
        ("status_saved", "The saved October thirtieth build log reports 90 passing tests and five skips. Those skips cover screenshot, X11 overlay, popup, urgency and tool workflows. That saved run is useful evidence, but doesn't certify today's uncommitted source."),
        ("status_release", "The project has broad implemented functionality, with release acceptance still open. Priorities include IPC reliability, validated reloads, geometry and migration correctness, plus real device, portal and fresh-install checks. Ordinary CI runs units and documentation gates; contracts remain manually triggered."),
    ]),
    ("Build, inspect and contribute", "A repeatable next step", [
        ("outro_build", "Use Meson to configure and compile, then run the Shale unit and contract suites in a suitable renderer environment. Keep the exact source revision, dependency identity and test results together so a passing report can be reproduced."),
        ("outro_inspect", "Inside a Shale session, shalec query -T shows the window tree. Read the generated reference for commands and configuration, and the wiki master record for release gates. Personal monitor and application settings should be adapted before using contributed configs."),
        ("outro_summary", "You now have the route through the project: configuration and input choose policy, the tree expresses arrangement, and the scene turns it into pixels. The next milestone is trustworthy behavior and release evidence across those boundaries."),
    ]),
]

SEGMENTS = [segment for _, _, beats in SECTIONS for segment in beats]
NARRATION = dict(SEGMENTS)
PRONUNCIATION = [
    (r"wlroots 0\.20", "wayland roots zero point twenty"),
    (r"SceneFX 0\.5", "scene effects zero point five"),
    (r"shalec node -f west", "shale C, node, dash F, west"),
    (r"shalec query -T", "shale C, query, dash capital T"),
    (r"init\.lua", "init dot loo ah"),
    (r"wlroots", "wayland roots"), (r"SceneFX", "scene effects"),
    (r"Xwayland", "ex wayland"), (r"X11", "ex eleven"),
    (r"Quickshell", "quick shell"), (r"shalec", "shale C"),
    (r"Lua", "loo ah"), (r"BSP", "B S P"), (r"IPC", "I P C"),
    (r"JSON", "jay son"), (r"GPU", "G P U"), (r"CI", "C I"),
    (r"PAM", "pam"), (r"UI", "U I"), (r"C", "see"),
    (r"README", "read me"), (r"src", "source"),
]


def spoken(text):
    for pattern, replacement in PRONUNCIATION:
        text = re.sub(rf"(?<![\w-]){pattern}(?![\w-])", replacement, text)
    return text
