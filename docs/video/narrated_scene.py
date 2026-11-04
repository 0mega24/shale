"""Voice-paced Manim base scene plus layout helpers for technical explainers.

Copy this file next to your scene and `from narrated_scene import *`.

Pacing model: `self.say(key)` finishes the previous segment, starts the audio for
`key` and sets a deadline. Animations you play afterwards happen while the voice
talks. The next `say()` (or `done()`) waits until the voice has finished plus a
short breath. So the narration sets the length of each beat, and animations only
need to fit inside it. With no audio generated yet, segments fall back to an
estimated speaking rate, so silent layout previews still render.

Subtitles: call `self.write_subtitles(path)` at the end of construct(); it writes
an SRT from the real segment start/end times.

Works with Manim Community 0.19 through 0.22. Text only (Pango), no LaTeX; uses
the generic fontconfig families "Sans" and "Monospace" so renders match on any host.
"""

import json
import sys
from pathlib import Path

from manim import *  # noqa: F401,F403  (re-exported for the scene file)

# ---------- palette (dark, high contrast; one color per actor/concept) ----------
BG = "#0f1117"
FG = "#e6e6e6"
MUTED = "#9aa0aa"
BLUE = "#5aa9f2"
GREEN = "#6fd38a"
ORANGE = "#f2a65a"
PURPLE = "#b48ef0"
RED = "#f26b6b"
YELLOW = "#f2d45a"
SANS = "Sans"
MONO = "Monospace"

config.background_color = BG


def txt(s, size=28, color=FG, font=SANS, **kw):
    return Text(s, font=font, font_size=size, color=color, **kw)


def mono(s, size=20, color=FG):
    return Text(s, font=MONO, font_size=size, color=color)


def fit(mob, width):
    """Shrink (never grow) a mobject to a maximum width."""
    if mob.width > width:
        mob.scale_to_fit_width(width)
    return mob


def node(label, sub=None, color=FG, w=3.0, h=1.5):
    """Rounded box with a title and optional muted subtitle."""
    box = RoundedRectangle(corner_radius=0.15, width=w, height=h, stroke_color=color,
                           stroke_width=3, fill_color=color, fill_opacity=0.08)
    title = fit(txt(label, 28, color), w - 0.3)
    group = VGroup(box, title)
    if sub:
        title.move_to(box.get_center() + UP * 0.25)
        group.add(fit(txt(sub, 16, MUTED), w - 0.3).next_to(title, DOWN, buff=0.12))
    else:
        title.move_to(box)
    return group


def chip(label, color, size=18):
    """Filled pill label; good for states, packets, tags."""
    t = txt(label, size, BG)
    r = RoundedRectangle(corner_radius=0.08, width=t.width + 0.3, height=t.height + 0.2,
                         stroke_width=0, fill_color=color, fill_opacity=1)
    return VGroup(r, t.move_to(r))


def table(name, cols, color):
    """A database-table card: bold name over monospace column names."""
    head = txt(name, 22, color, weight=BOLD)
    body = VGroup(*[mono(c, 15, FG) for c in cols]).arrange(DOWN, aligned_edge=LEFT, buff=0.08)
    content = VGroup(head, body).arrange(DOWN, aligned_edge=LEFT, buff=0.15)
    return VGroup(SurroundingRectangle(content, color=color, buff=0.15, corner_radius=0.1), content)


def _srt_time(seconds):
    ms = int(round(seconds * 1000))
    h, ms = divmod(ms, 3_600_000)
    m, ms = divmod(ms, 60_000)
    s, ms = divmod(ms, 1000)
    return f"{h:02}:{m:02}:{s:02},{ms:03}"


class NarratedScene(Scene):
    """Subclass, set NARRATION (key -> text) and AUDIO_DIR, then use say()/done()."""

    NARRATION: dict = {}
    AUDIO_DIR: Path = Path("audio")
    WORDS_PER_SECOND = 2.7  # silent-preview estimate; Kokoro af_heart measures ~2.7
    BREATH = 0.4            # pause after each segment

    def setup(self):
        self.deadline = None
        self.cues = []
        self.heading_mob = None
        index = Path(self.AUDIO_DIR) / "durations.json"
        self.durations = json.loads(index.read_text()) if index.exists() else {}
        if not self.durations:
            print("narrated_scene: no audio/durations.json, rendering silent preview", file=sys.stderr)

    # ----- narration timing -----
    def now(self):
        return self.renderer.time

    def say(self, key):
        self.done()
        text = self.NARRATION[key]
        entry = self.durations.get(key)
        wav = Path(self.AUDIO_DIR) / f"{key}.wav"
        if entry and wav.exists():
            seconds = entry["seconds"]
            self.add_sound(str(wav))
        else:
            seconds = len(text.split()) / self.WORDS_PER_SECOND
        start = self.now()
        self.deadline = start + seconds
        self.cues.append((start, start + seconds, text))

    def done(self, pad=None):
        if self.deadline is None:
            return
        remaining = self.deadline + (self.BREATH if pad is None else pad) - self.now()
        if remaining > 0.05:
            self.wait(remaining)
        self.deadline = None

    def write_subtitles(self, path):
        self.done()
        lines = []
        for i, (start, end, text) in enumerate(self.cues, 1):
            lines += [str(i), f"{_srt_time(start)} --> {_srt_time(end)}", text, ""]
        Path(path).write_text("\n".join(lines))

    # ----- layout helpers -----
    def reset(self):
        """Finish narration, then fade everything out before the next section."""
        self.done()
        if self.mobjects:
            self.play(*[FadeOut(m) for m in self.mobjects], run_time=0.6)
        self.heading_mob = None

    def heading(self, s, step=None):
        label = f"{step}  ·  {s}" if step else s
        h = txt(label, 34, FG, weight=BOLD).to_edge(UP, buff=0.35)
        line = Line(LEFT * 6.6, RIGHT * 6.6, stroke_color=MUTED, stroke_width=1).next_to(h, DOWN, buff=0.15)
        self.heading_mob = VGroup(h, line)
        self.play(FadeIn(self.heading_mob, shift=DOWN * 0.2), run_time=0.7)

    def takeaway(self, s):
        """Short on-screen summary at the bottom. Remove anything else down there first."""
        t = fit(txt(s, 22, MUTED, line_spacing=0.9), 12.5).to_edge(DOWN, buff=0.3)
        self.play(FadeIn(t), run_time=0.5)
        return t

    def lifelines(self, names_colors, xs, top=2.3, bottom=-2.7):
        """Sequence-diagram actors. Use xs like [-4.5, 0, 4.5] or [-3.5, 3.5]."""
        group = VGroup()
        for (name, color), x in zip(names_colors, xs):
            head = node(name, None, color, w=2.4, h=0.7).move_to([x, top + 0.2, 0])
            life = DashedLine([x, top - 0.2, 0], [x, bottom, 0], stroke_color=color, stroke_opacity=0.5)
            group.add(VGroup(head, life))
        self.play(LaggedStart(*[FadeIn(g) for g in group], lag_ratio=0.2), run_time=1)
        return group

    def msg(self, x1, x2, y, label, color=FG, run_time=0.9, dashed=False):
        """Arrow between lifelines; x1 == x2 draws a self-note that stays on screen."""
        start, end = [x1, y, 0], [x2, y, 0]
        text = mono(label, 16, color)
        if x1 == x2:
            mark = Dot([x1, y, 0], color=color)
            fit(text, 5.5).next_to(mark, LEFT if x1 > 0 else RIGHT, buff=0.15)
            self.play(FadeIn(mark), FadeIn(text), run_time=run_time)
            return VGroup(mark, text)
        arrow = (DashedLine(start, end, stroke_color=color).add_tip(tip_length=0.18) if dashed else
                 Arrow(start, end, buff=0.05, stroke_color=color, stroke_width=3, tip_length=0.18,
                       max_tip_length_to_length_ratio=0.1))
        fit(text, abs(x2 - x1) + 1.0).next_to(arrow, UP, buff=0.05)
        self.play(GrowFromPoint(arrow, start), FadeIn(text), run_time=run_time)
        return VGroup(arrow, text)
