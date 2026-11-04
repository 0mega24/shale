"""Animated source walkthrough; render only when explicitly invoked by the user."""

import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from narrated_scene import *  # noqa: E402,F403
from narration import NARRATION, SECTIONS  # noqa: E402


# Three beats per section: label, explanation card, source pointer.
# Geometry is deliberately bounded: headings above y=2.8, cards above y=-2.5,
# and the final takeaway below y=-3.2 in Manim's default 16:9 frame.
CARDS = [
    [("Window policy", "Arrangement / focus / presentation", BLUE),
     ("Project scope", "Compositor + CLI + contributed desktop", GREEN),
     ("Source snapshot", "2026-11-03 · local changes included", YELLOW)],
    [("Runtime", "src/ + shalec/", BLUE),
     ("Support", "test/ + contrib/ + scripts/", GREEN),
     ("Project memory", ".wiki/MASTER.md + reference/ + archive/", PURPLE)],
    [("Client boundary", "Wayland / Xwayland / Unix command socket", BLUE),
     ("Rendering foundation", "wlroots backend → SceneFX scene → display", GREEN),
     ("Dependency selection", "Required API probe → installed library or pinned fallback", ORANGE)],
    [("Runtime wiring", "Display → backend → renderer → listeners", BLUE),
     ("Configuration order", "User init.lua → system init.lua → embedded defaults", PURPLE),
     ("Session integration", "Launcher + desktop entry + portal environment", GREEN)],
    [("Binary partition", "Each split divides one rectangle into two children", BLUE),
     ("Tree operations", "Focus / insert / swap / rotate / history", GREEN),
     ("Geometry boundary", "Policy rectangles → scene + client configuration", ORANGE)],
    [("Logical workspaces", "Monitor → desktop ring · group → role mappings", BLUE),
     ("Migration", "Disconnect → fallback ownership → reachable windows", ORANGE),
     ("Output mirrors", "Committed source buffer → clone or region mirror", GREEN)],
    [("Request", "shalec node -f west", BLUE),
     ("Dispatch", "Resolve selector → change focus → respond / publish", GREEN),
     ("Reliability debt", "Backpressure / framing / JSON correctness", YELLOW)],
    [("Lua staging", "Declarations → validation → application", PURPLE),
     ("Input routing", "Devices → seat / focus → client or native binding", BLUE),
     ("Keyboard move", "Choose target → choose zone → shared tiled drop", GREEN)],
    [("Client lifetime", "Close requested ≠ client destroyed", BLUE),
     ("Window policy", "Rules / scratchpads / layer-shell arrangement", PURPLE),
     ("Desktop integration", "Clipboard / DnD / activation / IME / constraints", GREEN)],
    [("Retained scene", "Geometry + effects + animation → composed output", BLUE),
     ("Visible blur", "Full redraw for correctness · no custom blur cache", ORANGE),
     ("Evidence limits", "Differential fixtures + hardware measurements", YELLOW)],
    [("Overview modes", "Exposé / filmstrip / carousel / Activities", PURPLE),
     ("Modal navigation", "Selection → close animation → target activation", BLUE),
     ("Deferred scope", "Zoom / extra layouts / richer Overview editing", YELLOW)],
    [("Lock begins", "Cover outputs → present covered frames → acknowledge", BLUE),
     ("Locker dies", "Remain locked → accept recovery locker", ORANGE),
     ("Capture boundary", "Restrict capture + input · physical acceptance pending", YELLOW)],
    [("Desktop UI", "Bar / launcher / panels / services", GREEN),
     ("Shell coordination", "shellctl + Shale IPC + monitor content rectangle", BLUE),
     ("Separate locker", "PAM authentication + pre-lock blurred snapshot", PURPLE)],
    [("Fresh checks · Nov 3", "Documentation + generated reference pass", GREEN),
     ("Saved tests · Oct 30", "90 pass / 5 skip · current runtime suites not rerun", YELLOW),
     ("Release gates", "Reliability + validation + application / hardware QA", ORANGE)],
    [("Build and check", "meson setup build\nmeson compile -C build", BLUE),
     ("Inspect a session", "shalec query -T", GREEN),
     ("Next milestone", "Reproducible correctness and release evidence", PURPLE)],
]

SOURCES = [
    "README.md · meson.build", "src/meson.build · .wiki/MASTER.md",
    "src/main.c · meson.build · subprojects/scenefx.wrap",
    "src/main.c · src/config_lua.c · contrib/shale-session.in",
    "src/tree.c · src/history.c · .wiki/MASTER.md TD-12",
    "src/monitor.c · src/workspace_group.c · src/mirror.c",
    "shalec/main.c · src/ipc/{server,parse,selector,dispatch}.c",
    "src/config_lua.c · src/keybind.c · src/move_chord.c",
    "src/surface.c · src/xwayland.c · src/rule.c · src/scratchpad.c",
    "src/fx.c · src/output.c · src/scene_effects.c · README.md",
    "src/overview.c · src/overview_layout.c · src/easymotion.c",
    "src/session_lock.c · src/idle.c · test/session_lock_contract.py",
    "contrib/quickshell/README.md · services/ · lock/ · scripts/",
    "docs/video/STATUS.md · .github/workflows/ci.yml",
    ".wiki/MASTER.md · .wiki/reference/ · CONTRIBUTING.md",
]


class Explainer(NarratedScene):
    NARRATION = NARRATION
    AUDIO_DIR = HERE / "audio"

    def setup(self):
        super().setup()
        if os.environ.get("SILENT_PREVIEW") == "1":
            self.durations = {}
        if os.environ.get("REQUIRE_NARRATION") == "1":
            missing = [k for k in self.NARRATION
                       if k not in self.durations or not (self.AUDIO_DIR / f"{k}.wav").exists()]
            if missing:
                raise RuntimeError(f"Missing narration segments: {missing}")

    def construct(self):
        for index, (title, subtitle, beats) in enumerate(SECTIONS):
            self.heading(title, str(index + 1).zfill(2))
            self.add(fit(txt(subtitle, 22, MUTED), 12).move_to(UP * 2.3))
            self.add(fit(mono(SOURCES[index], 16, MUTED), 12.4).move_to(DOWN * 3.25))
            previous = None
            for beat, ((key, _), (label, detail, color)) in enumerate(zip(beats, CARDS[index])):
                self.say(key)
                if previous is not None:
                    self.play(FadeOut(previous), run_time=0.3)
                if index == 4 and beat == 0:
                    previous = self.partition_diagram()
                elif index == 6 and beat == 1:
                    previous = self.command_diagram()
                else:
                    previous = self.card(label, detail, color, index, beat)
                self.done()
            self.reset()
        self.write_subtitles(HERE / "explainer.srt")

    def card(self, label, detail, color, section, beat):
        card = node(label, color=color, w=10.8, h=1.05).move_to(UP * 0.9)
        body = fit(txt(detail, 28, FG, line_spacing=1.2), 11.4).move_to(DOWN * 0.35)
        progress = VGroup(*[Dot(radius=0.065, color=color if b <= beat else MUTED)
                            for b in range(3)]).arrange(RIGHT, buff=0.18).move_to(DOWN * 2.1)
        group = VGroup(card, body, progress)
        self.play(FadeIn(card, shift=UP * 0.15), run_time=0.6)
        self.play(FadeIn(body), FadeIn(progress), run_time=0.6)
        return group

    def partition_diagram(self):
        outer = Rectangle(width=9, height=3.3, color=BLUE).move_to(DOWN * 0.2)
        vertical = Line([-0.9, -1.85, 0], [-0.9, 1.45, 0], color=GREEN)
        horizontal = Line([-0.9, -0.2, 0], [4.5, -0.2, 0], color=PURPLE)
        labels = VGroup(txt("A", 40, BLUE).move_to([-2.7, -0.2, 0]),
                        txt("B", 40, GREEN).move_to([1.8, 0.6, 0]),
                        txt("C", 40, PURPLE).move_to([1.8, -1, 0]))
        self.play(Create(outer), run_time=0.5)
        self.play(Create(vertical), FadeIn(labels[0]), run_time=0.6)
        self.play(Create(horizontal), FadeIn(labels[1:]), run_time=0.6)
        caption = txt("split(A, split(B, C))", 22, MUTED).move_to(DOWN * 2.4)
        self.play(FadeIn(caption), run_time=0.4)
        return VGroup(outer, vertical, horizontal, labels, caption)

    def command_diagram(self):
        boxes = VGroup(*[node(label, color=color, w=3.2, h=1.2).move_to([x, 0.7, 0])
                         for label, color, x in [("shalec", BLUE, -4.4),
                                                 ("IPC dispatch", ORANGE, 0),
                                                 ("Tree / focus", GREEN, 4.4)]])
        arrows = VGroup(*[Arrow(boxes[i].get_right(), boxes[i + 1].get_left(),
                               buff=0.12, color=FG) for i in range(2)])
        result = fit(txt("Status + payload return · subscribers follow state changes", 24, MUTED), 12)
        result.move_to(DOWN * 1.2)
        self.play(LaggedStart(*[FadeIn(b) for b in boxes], lag_ratio=0.15), run_time=1)
        self.play(*[GrowArrow(a) for a in arrows], run_time=0.7)
        self.play(FadeIn(result), run_time=0.5)
        return VGroup(boxes, arrows, result)
