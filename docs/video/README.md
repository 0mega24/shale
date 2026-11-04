# Narrated Shale project walkthrough

Prepared with the local `narrated-explainer-video` skill from
`/home/omega24/.claude/skills/narrated-explainer-video/SKILL.md`.
This is an animated source walkthrough, not captured desktop footage.
The narration covers 15 sections and 45 spoken beats, including the contributed
Quickshell desktop and the project's validation limits.

From the repository root, render the final narrated video yourself:

```sh
sh docs/video/render.sh high
```

If Docker uses `/var/lib/docker`, use the local pipeline instead:

```sh
sh docs/video/render-local.sh high
```

This creates a Python environment and downloads verified model files under
`/data/omega24/.cache/shale-video`, then generates the same output. It requires
Python with venv/pip, Cairo/Pango development packages, `pkg-config`, FFmpeg,
`espeak-ng`, `curl` and `sha256sum`. Override `VIDEO_CACHE_DIR` with another path
under `/data` if desired. It uses Manim 0.22 for newer Python compatibility.
`preview`, `low`, `VOICE` and `SPEED` work with both scripts. The local pipeline
has been syntax-checked, but dependency installation and rendering are untested.
Directory checks resolve symlinks, so a home-directory alias pointing into
`/data` works too. A rejected path is printed in full for diagnosis.

Output: `docs/video/shale-walkthrough-high.mp4`, 1920×1080 at 30 fps,
Kokoro `af_heart` voice at speed 1.0, with selectable English subtitles.
The 1,516-word script estimates about 9.4 minutes of speech, roughly 10–11
minutes including transitions. Actual length is determined by generated speech.
The renderer prints the measured duration with `ffprobe`.

Docker, a running daemon, and `realpath` are required. The first render downloads
the pinned Manim image, builds the local TTS image, and downloads the Kokoro
model and voice files with checksum verification. Docker image/build storage
must resolve under `/data`; the script checks this before building. Keep this
checkout on `/data` too. Audio, Manim media and final outputs stay in this
directory and are ignored by Git. The Docker build context excludes generated
media. No compositor session is started or changed by the video renderer.

For a silent layout preview or a smaller narrated render:

```sh
sh docs/video/render.sh preview
sh docs/video/render.sh low
VOICE=af_heart SPEED=1.1 sh docs/video/render.sh high
```

`preview` writes `media/videos/explainer/480p15/Explainer.mp4` and deliberately
ignores cached audio. `low` writes `shale-walkthrough-low.mp4` at 480p/15 fps.
Run sequentially: these modes share media and subtitle paths.

After rendering, inspect contact sheets and silence detection (requires local
FFmpeg), then watch once to judge pronunciation and timing:

```sh
sh docs/video/qa_frames.sh docs/video/shale-walkthrough-high.mp4 docs/video/qa 15
```

The renderer also runs the bundled statistical audio checker. Its outlier
messages are review prompts, not a guarantee of intelligible pronunciation.
Do not treat a successful encode or an absence of outliers as visual QA.

Edit `narration.py` for the spoken script and pronunciation substitutions;
`explainer.py` contains the visual storyboard, diagrams and source pointers.
The copied `narrated_scene.py` sets each beat's length from its audio and writes
the timed subtitles. TTS caches segments by spoken text, voice and speed.
`Dockerfile.tts`, `tts.py`, `check_audio.py` and `qa_frames.sh` are the skill's
bundled helpers. No TeX installation is needed.

See [STATUS.md](STATUS.md) for the dated project review, evidence and limits.
Source files were syntax-checked and the storyboard/narration mapping was
checked without rendering. No image build, model download, TTS, silent preview,
or video render was run during preparation. Visual layout, pronunciation and
container execution remain unverified until you run the pipeline.
