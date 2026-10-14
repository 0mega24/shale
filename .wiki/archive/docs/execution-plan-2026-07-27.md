> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../../MASTER.md). Original location: `docs/execution-plan-2026-07-27.md`. Claims below are preserved history.

# Shale Execution Plan (2026-07-27)

Reconciliation of `docs/phase-audit.md` against the real tree, followed by
an ordered, promptable work plan through 0.1.0 — including the
**Overview (Mission Control)** feature inspired by `gfhdhytghd/hymission`
and `richardgv/skippy-xd`.

This document is the *sequencing* authority. It does not replace
`docs/roadmap.md` (phase definitions), `SCOPE.md` (what's allowed in),
`docs/ipc.md` (frozen protocol), or `docs/phase-audit.md` (evidence
ledger). It says **what order to do things in, and what to say to start
each one.**

---

## Part 0 — Audit vs. reality

I checked `docs/phase-audit.md`'s claims against the actual tree
(`src/`, `test/`, `meson.build`, `git log`, registered Meson tests).

### The audit is substantially accurate

Every source-level claim I spot-checked holds. `src/ipc/*` is real and
feature-shaped as described; `src/ipc/state.c` + `json_parse.c` exist;
`test/contract/` has all 16 fragments named (`framing.sh`,
`client_kill.sh`, `unknown.sh`, `waybar.sh`, `transient.sh` included);
the five "documented but unemitted" event fixes are real commits
(`9c47cb2`, `ba9e375`, `e5206d8`); the transient auto-float fix is
`db9b03d`. The audit's self-corrections (the `report` research error, the
stale foreign-toplevel note) are honest and land in the right place. This
is an unusually well-maintained evidence ledger.

### Gaps the audit does not record

| # | Finding | Where |
|---|---|---|
| **A1** | **Phase 1's NVIDIA exit criterion is silently unaddressed.** `docs/roadmap.md` Phase 1 exit test requires the three effect checks to pass "on the real NVIDIA triple-monitor rig from a TTY", and the roadmap's "NVIDIA validation" section makes it a *running* checkpoint for Phases 2–6. The only real-hardware evidence recorded is Intel Iris Xe / single eDP-1. The audit never names this as a gap — it reads as if real-DRM smoke closed the hardware question. | `docs/phase-audit.md` Phase 1 |
| **A2** | **Phase 1's "<200 MB RSS with three windows" exit item has no recorded measurement.** Phase 2's 100-cycle test incidentally recorded ~85 MB, which almost certainly satisfies it, but it's a different test and isn't cited for Phase 1. | Phase 1 exit evidence |
| **A3** | **The audit file stops at Phase 3.** There is no Phase 4/5/6/7 section at all. Phases 5 and 6 are substantially *implemented* (multi-monitor + hotplug + `wlr-output-management`, scratchpad, Xwayland, rules, session-lock, screencopy, `ext-image-copy-capture`, `xdg-decoration`, `data-control`, `idle-notify`, `xdg-activation`, `cursor-shape`) and contract-tested, but carry no gate status. The audit therefore *under*-reports the project. | whole file |
| **A4** | **`docs/architecture.md`'s module map is aspirational, not descriptive.** It lists `server.c`, `tree_scene.c`, `ipc/error.c`, and a `util/` directory that do not exist, and omits `easymotion.c`, `animation.c`, `animation_profile.c`, `session_lock.c`, `output_management.c`, `ipc/state.c`, `ipc/json_parse.c` that do. It still documents `hkd/shale-hkd.c` and `contrib/sxhkdrc.example` (Phase 4a deletes both) and describes `tree_scene.c` as a real rendering module (arch.md:93, :160, :198). The audit flags this only as "worth a cross-check" — it's confirmed stale. | `docs/architecture.md` |
| **A5** | **`PROJECT_STATUS.md` step 7 is stale.** It says monitor hotplug events are "still open… needs its own scope decision first". They were implemented and committed (`e5206d8`), and `docs/phase-audit.md` correctly records that. The two files disagree. | `PROJECT_STATUS.md:677-681` |
| **A6** | **"20/20 tests" is stale.** The tree now registers **21** `shale:` tests plus **3** `shale-hkd` tests. Both `PROJECT_STATUS.md` and Phase 0's exit evidence quote the old count. | multiple |
| **A7** | **Resolved by later docs updates:** feature PRDs must be admitted by `SCOPE.md` before code. Overview was admitted to Core, native cursor zoom was admitted as later-stage, and the 2026-08-05 planning pass added missing records for hybrid workspace groups, portal/OBS polish, touchpad gestures, non-BSP layouts, and screenshot/clipboard wrappers. | `SCOPE.md`, `prd-*.md` |
| **A8** | **Two known-real bugs are recorded but unowned.** (a) border-vs-actually-committed-size reconciliation in `apply_outer_box_with_border()` / `shale_border_update_box()` — always drawn from the *requested* box, never re-synced to what the client committed. (b) A general-protection fault inside `libwayland-server.so`, same instruction address twice, never investigated. Neither has a phase, an owner, or an exit criterion. | Phase 1 / `PROJECT_STATUS.md` |
| **A9** | **`external_rules_command` is still a dead config key** and `bsp.overflow_policy` is still a one-value hook. `SCOPE.md` explicitly flags the first as unresolved. Both are small, both are "decide or delete". | `SCOPE.md`, `src/config.c` |

### The one structural criticism

The project's real risk is not code quality — it's that **the gate model
has quietly inverted**. Phases 5 and 6 got built during Phase 1/3 audits
because the work was adjacent and cheap, while Phases 1, 2, and 3 all
remain formally open on evidence that is *inherently visual or
hardware-bound* (screenshots, NVIDIA, virtual-pointer injection). The
roadmap says "if the exit test fails, don't start the next phase"; in
practice five phases are in flight simultaneously and the audit is the
only thing holding the record together.

The plan below fixes that by **deciding, once, what each blocked exit
criterion is worth** — capture it, automate it, or formally re-scope it —
rather than leaving three gates open indefinitely behind evidence nobody
can produce in this environment.

---

## Part 1 — The meta-prompt

Paste this at the top of any session working this plan. It is the
standing context; the per-step prompts in Part 2 assume it.

```text
You are working on shale, a bspwm-style tiling Wayland compositor written
in C on wlroots 0.20 + SceneFX 0.5, with a bspwm-compatible IPC socket and
a `shalec` CLI client. Repo root: /data/omega24/projects/shale.

READ FIRST, EVERY SESSION (the harness only autoloads CLAUDE.md):
  - AGENTS.md              — house rules for agents in this repo
  - SCOPE.md               — the in/later/never list. This is binding.
  - docs/roadmap.md        — the 8 phases and their exit tests
  - docs/phase-audit.md    — the evidence ledger; the source of truth for
                             "is this actually done"
  - docs/execution-plan-2026-07-27.md — this plan, for ordering
  - docs/ipc.md            — the FROZEN protocol spec. Code conforms to
                             this document; the document does not get
                             edited to match code.

THE FIVE RULES THAT GOVERN THIS REPO:

1. SCOPE.md gates code. No feature enters src/ without a dated SCOPE.md
   entry justifying it. If you are about to write a feature and SCOPE.md
   does not name it, stop and write the entry first.

2. docs/ipc.md is frozen. It was written before the IPC code and the code
   implements it, not the reverse. If code and spec disagree, the code is
   wrong unless you make an explicit, argued case otherwise and record the
   decision.

3. Evidence, not assertion. docs/phase-audit.md distinguishes `complete`,
   `implemented, unverified`, `partial`, `planned`, `blocked`. Never write
   `complete` without both automated AND the required manual/hardware
   evidence, pasted in. If evidence is impossible in this environment, say
   so precisely and name the blocker — do not silently upgrade a status.
   The existing audit's honesty (including its recorded self-corrections)
   is the standard to match.

4. Never fork wlroots or scenefx, never ship a custom shader, never add a
   custom Wayland protocol, never add a plugin runtime, never build a
   compositor-side widget or status bar. These are SCOPE.md "Never"
   entries and they are not negotiable.

5. Fix the real invariant, not the symptom. This repo has a track record
   of it (e.g. when emitting node_add crashed the tree unit test, the fix
   was initializing the list the test harness was missing, not adding a
   NULL check to shale_ipc_emit that production can never hit). Keep that
   bar.

BUILD AND TEST:
  meson setup build            # wraps fall back to subprojects/{wlroots,scenefx}
  meson compile -C build
  meson test -C build --print-errorlogs
  # headless needs: WLR_BACKENDS=headless WLR_RENDERER=gles2
  # WLR_RENDERER=pixman is a DEAD END — SceneFX asserts in its render pass.
  # Nix path: nix develop -c meson test -C build-nix --print-errorlogs

ENVIRONMENT BLOCKERS (known, not your bug, do not re-litigate):
  - Xephyr nested testing: host X server has no DRI3, so wlroots' x11
    backend cannot obtain a DRM fd. shale:effects_visual_xephyr_smoke
    always skips here.
  - grim/screenshots on real DRM: blocked by an upstream wlroots CRTC
    dealloc bug that tears down the wl_output global ~4s after modeset on
    this Intel machine. Root-caused, defensively mitigated in src/output.c,
    not fixable from shale. SCOPE.md forbids forking wlroots.
  - No virtual-pointer protocol, so pointer_action cannot be contract
    tested without new harness work.

COMMIT STYLE: subject line only, no body prose. Conventional-commit
prefixes as in git log (feat(scope):, fix(scope):, docs:, test(scope):).

WHEN YOU FINISH A STEP: update docs/phase-audit.md with the evidence, and
update PROJECT_STATUS.md's status. Do not let those two files drift from
each other — they have drifted before (see this plan, finding A5).
```

---

## Part 2 — Ordered steps

Each step: **why here**, **docs to read**, **the prompt**, **exit
evidence**.

Steps 1–6 are a *truth-and-close-out block*: they make the documentation
match the tree and shut the three open gates. Nothing new gets built until
that block is done, because every downstream estimate currently rests on
records that are partly stale.

---

### Step 1 — Documentation truth pass

**Why here:** Findings A4, A5, A6. `docs/architecture.md` currently
describes a tree that does not exist. Everything downstream (including
every prompt below) tells an agent to read these docs. Fixing them first
is the highest-leverage hour in this plan.

**Docs:** `docs/architecture.md`, `README.md`, `PROJECT_STATUS.md`,
`docs/phase-audit.md`, `docs/audit.md`

**Prompt:**
```text
Documentation truth pass. Several planning docs describe a tree that
doesn't exist. Reconcile them against the real source. Do not change any
code in src/ — this step is docs only.

1. docs/architecture.md "Module map" (~line 148-199) is aspirational, not
   descriptive. It lists server.c, tree_scene.c, ipc/error.c, and a util/
   directory that do not exist. It omits easymotion.c, animation.c,
   animation_profile.c, session_lock.c, output_management.c,
   ipc/state.c, ipc/json_parse.c, which do. Rewrite the map to match
   `ls src/ src/ipc/` exactly. Where the v2 plan intended a split that
   never happened, say so in one line rather than deleting the intent —
   e.g. tree-to-scene translation lives in tree.c/surface.c, not a
   separate tree_scene.c.

2. Same file, lines ~93 and ~198 describe tree_scene.c as a real
   rendering module. Fix to name the real call sites
   (shale_toplevel_apply_outer_box(), the relayout path in tree.c).
   Line ~96 references src/ipc_exec.c, which is now src/ipc/dispatch.c.

3. Same file, lines ~36 and ~187-188 and ~193 document shale-hkd and
   contrib/sxhkdrc.example. Phase 4a deletes both. Mark them as
   "removed in Phase 4a" rather than describing them as current
   architecture. Same for README.md's component table (line ~34) and
   its intro sentence (line ~7) which still advertises
   "sxhkd-compatible hotkeys".

4. PROJECT_STATUS.md's "Suggested Next Audit Steps" item 7 says monitor
   hotplug events are still open and need a scope decision. They were
   implemented in commit e5206d8 and docs/phase-audit.md records this
   correctly. Fix PROJECT_STATUS.md.

5. Both PROJECT_STATUS.md and docs/phase-audit.md's Phase 0 exit
   evidence quote "20/20 tests". Run `meson test -C build --list` and
   record the real count.

Then re-read all four docs end to end and report any OTHER drift you
find. Report what you changed; do not commit yet.
```

**Exit:** `docs/architecture.md`'s module map matches `ls src/`. No doc
claims a file that isn't there. Test counts are real.

---

### Step 2 — Governance: keep SCOPE.md and PRDs aligned

**Why here:** Finding A7 was resolved by later docs updates, but this is
still the guardrail for every feature in this repo. Features may be
planned as PRDs, but code does not enter `src/` until `SCOPE.md` admits
the idea and records the sequencing decision.

**Docs:** `SCOPE.md`, `docs/prd-overview-mission-control.md`,
`prd-native-zoom.md`, `prd-hybrid-workspace-groups.md`,
`prd-portal-obs-polish.md`, `prd-touchpad-gestures.md`,
`prd-non-bsp-layouts.md`, `prd-screenshot-clipboard-wrappers.md`

**Prompt:**
```text
SCOPE.md governance pass. Reconcile every PRD against SCOPE.md and the
roadmap before writing feature code.

1. Confirm every PRD has a corresponding SCOPE.md entry, either Core or
   Later stage, with an unlock condition if it is deferred.

2. Confirm `docs/roadmap.md` sequences Core PRDs explicitly. As of
   2026-08-05, hybrid workspace groups are Phase 4d and overview must
   consume that topology before all-monitor overview is designed.

3. Confirm deferred PRDs have a planning record and no parser/code entry
   points yet: native cursor zoom, portal/OBS polish, touchpad gestures,
   non-BSP layouts, screenshot/clipboard wrappers.

4. If a new PRD is found with no SCOPE entry, add the SCOPE entry or mark
   the PRD out of scope before touching code.

Report the entries you wrote before committing.
```

**Exit:** SCOPE.md, PRDs, roadmap sequencing, and `PROJECT_STATUS.md` do
not contradict each other about whether a feature is Core, later-stage,
planned only, or implemented.

---

### Step 3 — Close the Phase 1 gate

**Why here:** Finding A1/A2. Phase 1 has been `partial` for two weeks on
evidence that cannot be produced in this environment. Either the
criterion is captured, or it is honestly re-scoped. Leaving it open
forever is the worst of the three options.

**Docs:** `docs/roadmap.md` §Phase 1 + §"NVIDIA validation",
`docs/phase-audit.md` §Phase 1, `docs/testing.md`

**Prompt:**
```text
Close the Phase 1 gate in docs/phase-audit.md — by capturing evidence
where possible and by an explicit, argued re-scope where it isn't.
Phase 1 has been `partial` since the v2 reset and its blockers are
environmental, not code.

Three open items:

(a) NVIDIA. docs/roadmap.md's Phase 1 exit test requires the three
    effect checks on "the real NVIDIA triple-monitor rig from a TTY",
    and the roadmap's "NVIDIA validation" section makes an NVIDIA pass a
    running requirement for Phases 2 through 6. The only real-hardware
    evidence ever recorded is Intel Iris Xe on a single eDP-1 output.
    docs/phase-audit.md does not currently name this as a gap at all —
    it reads as though real-DRM smoke closed the hardware question.
    Determine whether that NVIDIA rig is actually available. If it is,
    run test/phase4_daily_startup.sh there and record real evidence. If
    it is NOT available, say so explicitly in the audit and re-scope the
    roadmap: either downgrade NVIDIA from a per-phase gate to a
    pre-0.1.0-release gate in Phase 7, or mark Phases 1-6 `blocked` on
    it. Pick one and argue it. Do not leave the roadmap asserting a
    per-phase requirement that nothing is enforcing.

(b) The "<200 MB RSS with three windows" exit item has no recorded
    measurement. test/phase2_open_close_rss.sh already measures shale's
    own RSS from /proc/<pid>/smaps and recorded ~85 MB. Either extend
    that script (or add a sibling) to do the specific three-windows-open
    measurement Phase 1 asks for, run it, and paste the number into the
    Phase 1 exit evidence.

(c) Visual blur evidence. Recorded as blocked because grim can't work
    (the upstream wl_output teardown bug) and Xephyr can't work (no
    DRI3). Before accepting that, check whether wlr-screencopy can be
    driven directly from a small test client against the headless GLES
    backend — shale already advertises wlr-screencopy-v1 AND
    ext-image-copy-capture-v1 with an output capture source. If a
    headless screencopy grab of a blurred window is feasible, that is a
    real automated visual test and it closes this item permanently. If
    it isn't, record precisely why.

Update docs/phase-audit.md's Phase 1 status and evidence. It may end up
`complete`, or `blocked` with a named blocker — both are acceptable
outcomes. `partial` with no plan is not.
```

**Exit:** Phase 1 is `complete` or `blocked` with a named blocker and a
roadmap decision on NVIDIA. Not `partial`.

---

### Step 4 — Close the Phase 2 gate

**Why here:** Same reasoning, smaller surface. Phase 2's only gap is
three visual captures, and Step 3(c) may have just produced the tool for
them.

**Docs:** `docs/roadmap.md` §Phase 2, `docs/phase-audit.md` §Phase 2

**Prompt:**
```text
Close the Phase 2 gate. Phase 2 is `implemented, unverified`; the RSS
criterion now has real evidence (test/phase2_open_close_rss.sh, 524 kB
over 100 cycles). The only remaining items are three visual captures:
a three-window spiral-tiling screenshot with blur and corners visible, a
one-frame rotate with no flicker, and a monocle-reorder screengrab.

If Step 3(c) established a working headless screencopy capture path, use
it: write a test that opens three headless clients, asserts the spiral
BSP geometry through `query -T` (which is already exact and automatable),
and captures a frame to prove the effects are on. The geometry half of
all three items is fully automatable through IPC today and should be
automated regardless of whether the pixel capture works — a `query -T`
assertion that a rotate produced the expected tree and rectangles is
stronger evidence than a screenshot for everything except "did it
flicker".

For the genuinely visual residue (flicker specifically — a single-frame
artifact no screenshot catches anyway), state plainly in the audit that
it requires an interactive session and record it as such rather than
pretending an automated test covers it.

Update docs/phase-audit.md Phase 2 status accordingly.
```

**Exit:** Phase 2 `complete`, or `complete` with one precisely-named
interactive-only residue.

---

### Step 5 — Close the Phase 3 gate

**Why here:** Two named blockers, both real, both decidable. Note the
monitor-identity decision here **feeds directly into Stage 4b**, which is
why it must be settled before Step 7.

**Docs:** `docs/ipc.md` §11, `docs/roadmap.md` §Phase 3 + §Phase 5,
`prd-lua-config-core.md`

**Prompt:**
```text
Close the Phase 3 gate. docs/phase-audit.md names exactly two blockers.

(1) Monitor-identity persistence. `query -M --json`'s identity object is
    a live read off wlr_output; docs/ipc.md §11 specs a
    <MAKE>:<MODEL>:<SERIAL> selector form and pending-profile behavior
    that don't exist. This is ALSO a Phase 5 deliverable and ALSO a
    Stage 4b deliverable (roadmap: "EDID make/model/serial identity
    captured for monitors; identity selectors work for
    monitor/config_for() profile declarations"). It is specified in
    three places and implemented in none.

    Decide where it lands, once. Recommend: implement the identity
    SELECTOR form now as Phase 3 work (it is pure parser/selector
    resolution in src/ipc/selector.c, it is what docs/ipc.md §11
    actually specifies at the protocol level, and it is exactly the kind
    of thing the frozen-spec rule says should exist before Phase 4
    builds on it), and defer the PENDING-PROFILE STORE to Stage 4b,
    where Lua's monitor() declaration is the natural thing that
    populates it. Write that split into docs/roadmap.md so Phase 5 and
    Stage 4b stop both claiming it.

(2) pointer_action and monitor hotplug are build-verified only, not
    contract-tested, because there is no virtual-pointer protocol and no
    way to add/remove a headless output after boot.

    For hotplug: this is the cheaper of the two. wlroots' headless
    backend can create outputs at runtime
    (wlr_headless_add_output). shale only exposes
    SHALE_HEADLESS_EXTRA_OUTPUTS at startup. Add a test-only IPC path or
    signal that adds/removes a headless output at runtime, gated behind
    the same headless-test conventions the tree already uses, and
    contract-test monitor_connect/monitor_disconnect through subscribe.
    Note that wiring hotplug up already exposed one real production
    startup-ordering bug (ipc.connections uninitialized) — a runtime
    harness is likely to expose more, which is the point.

    For pointer_action: assess honestly whether implementing
    virtual-pointer-v1 purely for test injection is worth it. It would
    be a new Wayland protocol global, which brushes against SCOPE.md's
    "no custom protocols" (virtual-pointer is a real wlroots protocol,
    not a custom one, so it is permitted — but it is still surface area
    added for testing). Recommend against it for now, and instead record
    pointer_action's status precisely in the audit as build-verified,
    with the harness gap named. Do not silently call it done.

Update docs/phase-audit.md Phase 3 status.
```

**Exit:** Phase 3 `complete`; the identity-work split is written into the
roadmap in exactly one place.

---

### Step 6 — Backfill Phases 5 and 6, and adopt the two orphan bugs

**Why here:** Findings A3 and A8. Substantial Phase 5/6 work exists with
no gate record at all, and two real bugs have no owner. This step makes
the ledger complete before new features start landing on top of it.

**Docs:** `docs/roadmap.md` §§Phase 5, 6; `docs/phase-audit.md`;
`PROJECT_STATUS.md`

**Prompt:**
```text
docs/phase-audit.md stops at Phase 3, but Phases 5 and 6 are
substantially implemented and contract-tested. The audit currently
UNDER-reports the project.

1. Write real Phase 5 and Phase 6 sections in docs/phase-audit.md, in
   the same format as the existing sections (Implemented / Partial or
   remaining / Exit evidence / Blocked or decisions). Audit each
   deliverable in docs/roadmap.md against the actual source — do not
   assume something works because a file exists. Phase 5 covers
   per-output monitors, hotplug migration, monitor identity/profiles,
   wlr-output-management, the desktop/monitor command surface, scoped
   config, the rule engine's full option set, the scratchpad's three
   invariants, Xwayland, and presel UI. Phase 6 covers
   ext-session-lock-v1, wlr-screencopy + ext-image-copy-capture,
   xdg-decoration, portal support, cursor themes, integer output
   scaling, and the shalec screenshot/clipboard convenience commands.
   Be specific about which are genuinely done vs. wired-but-unexercised
   — several of these are protocol globals advertised without any test
   driving them, and the audit should say so.

2. Adopt the two orphan bugs. Both are recorded in prose and owned by
   nobody:
   (a) Border geometry never reconciles against what the client actually
       committed. apply_outer_box_with_border() and
       shale_border_update_box() always draw from the REQUESTED box. A
       client that refuses a configure (fixed-size dialogs are the known
       case) gets a border that doesn't match its rendered size. The
       recorded reason for deferring is fear of jitter during
       interactive resize — that is a real concern and the fix should
       reconcile on commit only when no interactive resize is in flight.
       Give it a phase and an exit criterion.
   (b) dmesg showed two pre-session shale processes taking a
       general-protection fault inside libwayland-server.so at the same
       instruction address. Never investigated. Same address twice is a
       deterministic bug, not cosmic rays. Check for a core dump or
       coredumpctl record, and either root-cause it or file it in the
       audit as `blocked` with what you tried.

3. Also give bsp.overflow_policy an exit criterion. It is currently a
   config key with exactly one implemented value, documented as a
   "discoverability hook". Either implement a second policy or document
   it as intentionally single-valued. A key that can only hold its
   default is worse than no key.

Update PROJECT_STATUS.md to match.
```

**Exit:** The audit covers Phases 0–6. Every known bug has a phase and an
exit criterion.

---

### Step 7 — Phase 4a: Lua VM core

**Why here:** The truth-and-close-out block is done; the baseline is
audited and stable, which is the precondition `PROJECT_STATUS.md` and the
roadmap both set for starting 4a. This is the largest single piece of
remaining work and the one everything user-facing depends on.

**Docs:** `prd-lua-config-core.md`, `plan-lua-config-core.md`,
`docs/roadmap.md` §Stage 4a, `SCOPE.md` (Lua entry, 2026-07-18)

**Prompt:**
```text
Implement Phase 4 Stage 4a: the Lua VM core. The PRD
(prd-lua-config-core.md) and implementation plan (plan-lua-config-core.md)
are both written — read both fully before starting, and follow the plan's
sequencing rather than inventing your own.

Deliverables, per docs/roadmap.md Stage 4a:
- LuaJIT vendored via a Meson wrap and linked into the compositor.
- ~/.config/shale/init.lua loading, honoring $XDG_CONFIG_HOME, falling
  back to an installed /etc/xdg/shale/init.lua.
- require() works for modules in the shale config dir; full LuaJIT stdlib
  available.
- Lua API over the existing stores: bind(), rule(), config()/config{},
  config_for().
- Lua-owned PROVENANCE on config entries, bindings, and rules. This is
  the subtle part and the plan covers it: a reload must clear only what
  the previous Lua run created, while leaving anything a user set live
  through shalec untouched.
- Atomic SIGUSR1 reload: evaluate a complete candidate config into a
  staging structure, full-replace Lua-owned state only on success.
- config_reload_error IPC event plus stderr logging on rejection.
- Protected calls around all Lua evaluation — a broken config must never
  crash or half-mutate the compositor.
- Remove shale-hkd, sxhkdrc parsing, and all shale-hkd build/test targets
  from the tree.

Two things to get right that the roadmap states but is easy to skate
past:
- config_reload_error is a NEW event type. docs/ipc.md is frozen, so
  adding an event is a spec change, not a code change: update
  docs/ipc.md's §6 event catalogue with a concrete wire format FIRST
  (terse and --json), the same shape as the existing entries, then
  implement to it. Every event in that catalogue must have a real emit
  site — that invariant was hard-won this month and must not regress.
- Removing shale-hkd deletes three registered Meson tests
  (shale-hkd:expand, :load, :real_sxhkdrc). Update the recorded test
  count everywhere it appears, and update docs/architecture.md and
  README.md, which Step 1 already marked these as "removed in Phase 4a".

Exit test is docs/roadmap.md Stage 4a's, verbatim. Record evidence in a
new Phase 4 section in docs/phase-audit.md.
```

**Exit:** Stage 4a exit test passes; `shale-hkd` is gone from the tree.

---

### Step 8 — Phase 4b: profiles, monitor identity, autostart

**Why here:** Consumes Step 5's identity-selector decision and Step 7's
provenance machinery.

**Docs:** `docs/roadmap.md` §Stage 4b, `docs/ipc.md` §11,
`docs/architecture.md` (identity design notes, ~line 136)

**Prompt:**
```text
Implement Phase 4 Stage 4b: profiles, monitor identity, and autostart,
per docs/roadmap.md.

- Runtime named profile store seeded from the built-in animation/effect
  defaults, with profile(kind, opts) able to override a built-in by name
  or add a new one. Note docs/ipc.md §12 already documents six built-in
  animation profiles (default, appear, slide-right, slide-up, skippy,
  none) — the store must seed from those exact names and behaviors, and
  `skippy` in particular is about to gain its first real consumer in the
  overview work (Step 10/11).
- animation.profile and rule-based profile selection resolve against the
  runtime table rather than the compiled-in one.
- EDID make/model/serial identity captured per monitor; identity
  selectors working for monitor and config_for() declarations. Step 5
  should have landed the SELECTOR form already — this stage adds the
  PENDING PROFILE STORE: a profile declared for a monitor that isn't
  connected yet is held and applied the moment a matching output binds,
  covering position, mode, desktop ring, and scoped config.
- monitor(identity, opts) and shale.monitors() Lua API.
- autostart{} running configured commands exactly once at session
  startup and never again on SIGUSR1 reload. Reuse the existing spawn
  helper (the one scratchpad uses) rather than adding a second one, and
  make sure children are reaped on every quit path — that was fixed once
  already in commit b662d78.

Exit test is docs/roadmap.md Stage 4b's, verbatim. The unplug/replug-on-
a-different-port test is the one that actually proves this stage; if the
hardware to run it isn't available, say so in the audit rather than
substituting a weaker test silently.
```

**Exit:** Stage 4b exit test passes; identity profiles survive a port
change.

---

### Step 9 — Phase 4c: idle policy

**Why here:** Smallest 4-stage, and `ext-idle-notify-v1` is already wired
with activity notification in `src/seat.c` / `src/input.c`.

**Docs:** `docs/roadmap.md` §Stage 4c

**Prompt:**
```text
Implement Phase 4 Stage 4c: idle policy, per docs/roadmap.md.

- idle{} Lua API taking ordered timeout/action entries.
- Consume ext-idle-notify-v1 for the timers. The protocol global and the
  activity notifications are ALREADY wired
  (wlr_idle_notifier_v1_create in src/main.c, and
  wlr_idle_notifier_v1_notify_activity called from pointer motion,
  pointer button, and keyboard key handling) — this stage adds the
  timer/notification consumption, not the protocol.
- "dim" is an internal scene-wide overlay, not a spawned client.
- "lock", "suspend", and arbitrary string actions spawn through the same
  shared command helper autostart and scratchpad use.
- idle_state IPC event on entering dim/lock/suspend and on returning
  active. Same rule as Stage 4a's config_reload_error: this is a new
  event type, so add the wire format to docs/ipc.md §6's catalogue
  first, then implement to it.

Watch the interaction with session lock: shale already implements
ext-session-lock-v1 with output-sized lock surfaces stacked topmost. The
dim overlay must not fight the lock surface for stacking, and Phase 6's
exit test explicitly requires idle policy to coexist with session lock
and screencopy clients.

Exit test is docs/roadmap.md Stage 4c's, then the Phase 4 exit test
(4a+4b+4c plus a full workday daily-drive session from Lua config with no
compositor restart). Record in docs/phase-audit.md.
```

**Exit:** Phase 4 `complete`; a full day driven from `init.lua`.

---

### Step 10 — Overview: the rendering spike

**Why here:** This is the feature you asked for, and this step is the
reason it comes after Phase 4 rather than before. The PRD's own Open
Question 1 says the multi-surface proportional scaling requirement
"needs a spike before committing FR-P2's fidelity bar" — so spike it
before writing the feature, not during. It's also after Step 7 because
Stage 4a rewrites `keybind.c`'s ownership, and FR-I3's switch mode needs
modifier-release detection in exactly that file.

**Docs:** `docs/prd-overview-mission-control.md` (all of it, especially Open
Questions), `src/animation.c`, `src/animation_profile.c`,
`src/surface.c`'s `animation_apply_box`, `src/easymotion.c`

**Prompt:**
```text
Rendering spike for the Overview (Mission Control) feature. Read
docs/prd-overview-mission-control.md in full first. Do NOT implement the
feature in this step — the PRD flags four open questions that must be
answered with real code experiments before its MUSTs can be locked in.
Produce answers and a short spike report, plus throwaway or minimal
prototype code as needed.

Q1 (the big one, PRD Open Question 1 / FR-P2): multi-surface
proportional scaling. src/surface.c's animation_apply_box currently sets
a single wlr_scene_buffer_set_dest_size for every buffer in a window,
which is only correct for single-surface windows. A window with
subsurfaces or popups must shrink as ONE coherent image: every buffer in
the subtree scaled AND repositioned proportionally about the window
origin. Determine whether scenefx/wlroots 0.20 exposes a clean
per-subtree scale, or whether shale must compute per-buffer dest size and
offset itself. If it's the latter, prototype it and find out how it
behaves when a popup repositions while scaled. Answer the PRD's
follow-up: is freezing popup geometry while the overview is open
acceptable?

Q2 (PRD Open Question 2 / FR-I3): switch mode. Does src/keybind.c's
current bind/chord machinery expose modifier RELEASE events, or is new
input plumbing needed? This determines whether hold-Super-tap-Tab-release-
to-commit is v1-feasible as specified. Check this against whatever
keybind.c looks like after Stage 4a.

Q3 (PRD Open Question 3 / FR-P4): do visible-desktop windows genuinely
keep committing frames while an easymotion-style input grab is active, or
does the grab suppress their frame callbacks? Test it with the existing
easymotion grab — if frame callbacks stall, "live previews" degrades to
"last frame" even for the visible desktop and FR-P4 needs rewording.

Q4 (PRD Open Question 8 / FR-S2): a fullscreen window escapes into
fullscreen_tree. Confirm it can be scaled and slotted into its desktop
section like any other preview, and decide whether entering the overview
should implicitly drop fullscreen state.

Deliverable: a spike report at docs/overview-spike.md with a concrete
answer to each, and a recommendation on whether each affected PRD
requirement stays a MUST, softens to a SHOULD, or moves to the PRD's
Phase 2 list. Then amend docs/prd-overview-mission-control.md's Open Questions
section with the resolutions. Do not start implementation.
```

**Exit:** `docs/overview-spike.md` exists; every PRD open question has an
answer; the PRD's MUSTs are honest.

---

### Step 11 — Overview: amend the PRD with skippy-xd's model, then build v1

**Why here:** The existing PRD is derived from `hymission` (Hyprland
exposé). `skippy-xd` is a meaningfully different design in four specific
ways, and folding those in is cheaper before implementation than after.

#### What skippy-xd actually adds over hymission

The existing PRD covers hymission well. `richardgv/skippy-xd`'s design
contributes four things it doesn't:

1. **Two distinct layouts, not one layout with two input modes.**
   skippy-xd separates *expose* (all windows spread non-overlapping) from
   *switch* (a centered horizontal filmstrip of thumbnails, alt-tab
   shaped). The PRD's FR-I3 currently reuses the exposé layout with a
   selection cursor — that is a weaker interaction than a real filmstrip
   for the alt-tab case. This should become
   `overview.mode = expose | switch`, and `switch` should get its own
   strip layout.
2. **Scope filters.** skippy-xd's `-e`/`-a`/`-w` distinguish
   current-desktop, all-desktops, and current-window-class. The PRD's v1
   is all-desktops-grouped-by-section only. A `overview.filter` config key
   plus a CLI arg (`shalec overview --current-desktop`) is a small
   addition with real daily-driver value.
3. **Middle-click closes a thumbnail.** This answers the PRD's Open
   Question 6 (close-affordance ergonomics: modifier+jump-key vs. hover
   button) with a third option that adds no overlay chrome — which
   matters, because the PRD itself notes a hover close button is mildly
   in tension with SCOPE.md's no-widgets rule.
4. **Instant activation as a design constraint.** skippy-xd's whole
   daemon architecture exists to make activation instant. shale is
   already resident so it gets this free — but the *pre-warm* discipline
   (keep last-committed buffers, precompute layout on window-set change
   rather than on keypress) is the right way to hit the PRD's NFR-1
   (≤100 ms to interactive for ~30 windows).

And one nice coincidence: **`docs/ipc.md` §12 already documents an
animation profile literally named `skippy`** — "scale+fade (0.8→1.0,
~200ms) — for window-switcher/overview tools". It currently has no
consumer. The overview is what it was named for, and it should be the
default for `overview.animation`.

**Docs:** `docs/prd-overview-mission-control.md`, `docs/overview-spike.md`,
`docs/ipc.md` §12, `SCOPE.md` (the Step 2 entry), `src/easymotion.c`

**Prompt:**
```text
Amend the Overview PRD with skippy-xd's design contributions, then
implement Overview v1.

PART A — PRD amendment. docs/prd-overview-mission-control.md is derived from
gfhdhytghd/hymission. richardgv/skippy-xd is a second, meaningfully
different reference (X11 expose + alt-tab switcher). Add a "skippy-xd
derived requirements" section covering four things the current PRD
doesn't:

1. Two LAYOUTS, not one layout with two input modes. skippy-xd separates
   expose (windows spread non-overlapping) from switch (a centered
   horizontal filmstrip of thumbnails). The PRD's FR-I3 currently reuses
   the exposé layout with a selection cursor, which is a worse alt-tab.
   Add overview.mode = expose | switch, and give switch its own strip
   layout alongside the existing natural and grid algorithms.
2. Scope filters (skippy-xd's -e/-a/-w): current-desktop only,
   all-desktops-on-monitor (current v1 behavior), and current-app-id.
   Add an overview.filter config key plus a CLI form
   (shalec overview --current-desktop). Keep all-desktops as the default
   so the PRD's existing acceptance criteria still hold.
3. Middle-click closes a thumbnail. This resolves the PRD's Open
   Question 6 without adding overlay chrome — the PRD itself notes a
   hover close button is in mild tension with SCOPE.md's no-widgets
   rule. Make middle-click the primary close affordance and
   modifier+jump-key the keyboard equivalent; drop the hover button.
4. Pre-warm as an NFR-1 strategy: precompute layout on window-set change
   rather than on keypress, and rely on last-committed buffers rather
   than forcing repaints. skippy-xd needs a resident daemon for this;
   shale is already resident, so this is discipline rather than
   architecture.

Also: docs/ipc.md §12 already documents an animation profile named
`skippy` ("scale+fade 0.8→1.0, ~200ms — for window-switcher/overview
tools") which has no consumer today. It was named for exactly this.
Make it the default for the overview's open/close animation and say so
in the PRD.

PART B — implement Overview v1 against the amended PRD and the answers
in docs/overview-spike.md. Follow src/easymotion.c as the structural
template throughout — it is the established modal-overlay pattern in this
codebase (input grab, ensure-on-top reassert, Cairo/Pango labels,
{}-substituted action templates parsed back through ipc_parse/ipc_exec,
Escape to cancel, _clear teardown). Do not invent a second pattern.

Hard constraints, from SCOPE.md:
- No new Wayland protocol, no custom shader, no plugin runtime, no
  compositor-side widget beyond the overlay itself.
- Backdrop blur and preview corners come from scenefx setters. Nothing
  hand-written.
- All in-overview window operations (focus, close, move-to-desktop) go
  through the existing internal IPC/tree path, never bespoke tree
  mutation — so tree invariants, events, and rules stay consistent.

The requirement most likely to be gotten wrong is FR-P2 (multi-surface
proportional scaling); the spike exists specifically to de-risk it. The
second most likely is NFR-3 teardown — mirror easymotion's _clear
exactly, and confirm dismissing frees every overlay scene node, buffer,
and drag state.

docs/ipc.md is frozen, so the new `overview` subject and the overview.*
config keys are a spec change: write them into docs/ipc.md §5 and §11
(same style as the existing easymotion §) BEFORE implementing, then
implement to the spec. Also add the subject to
scripts/check-ipc-verb-coverage.sh's expectations if it takes a flag
table.

Exit: the PRD's acceptance criteria AC-1 through AC-14, plus the new
skippy-xd-derived ones. AC-14 in particular — with the overview never
opened, every existing contract test passes unchanged — is the
regression gate. Record evidence in docs/phase-audit.md as a new
"Phase 4.5 — Overview" section.
```

**Exit:** `shalec overview` works in both modes; AC-1…AC-14 pass; the
existing suite is unchanged.

---

### Step 12 — Phase 5 and Phase 6 formal close

**Why here:** Step 6 wrote the audit sections and found the real gaps.
This step closes them. Most of the work is already done; this is
finishing, not building.

**Docs:** `docs/roadmap.md` §§Phase 5, 6; `docs/phase-audit.md`'s new
sections from Step 6

**Prompt:**
```text
Close the Phase 5 and Phase 6 gates. Step 6 wrote real audit sections for
both and identified the actual gaps; Stage 4b landed monitor identity
profiles, which was Phase 5's clearly-missing piece.

Work through each remaining "Partial / remaining" item in those two audit
sections and either implement it or record it as blocked with a named
blocker. Then run each phase's exit test from docs/roadmap.md verbatim
and paste the evidence.

Phase 6's exit test is the one with real external dependencies —
swaylock, OBS capturing a specific window through screencopy,
xdg-desktop-portal-wlr screenshare in a real video-call client, and Phase
4c's idle policy coexisting with a session lock and a screencopy client.
These need actual third-party clients, not headless stubs. Where a client
isn't available, say so; don't substitute a weaker test.

Note that both phases' exit tests reference the NVIDIA rig per the
roadmap's running-checkpoint rule. Step 3 should have already decided
whether that requirement stands per-phase or moved to Phase 7 — follow
whatever that decision was rather than reopening it.
```

**Exit:** Phases 5 and 6 `complete` or `blocked` with named blockers.

---

### Step 13 — Phase 7: packaging and 0.1.0

**Why here:** Last, by definition. Note it inherits the NVIDIA decision
from Step 3 if that requirement was moved here.

**Docs:** `docs/roadmap.md` §Phase 7, `docs/ipc.md` (renders as
`shale-ipc(7)`), `prd-lua-config-core.md` (informs `shale-init.lua(5)`)

**Prompt:**
```text
Implement Phase 7: packaging and the 0.1.0 release, per docs/roadmap.md.

- Arch PKGBUILD for the BasaltOS repo; Nix flake (one already exists —
  extend it from a dev shell to a real package output); Debian packaging
  is nice-to-have, not required.
- systemd and dinit user service units.
- greetd session file; sample /etc/xdg/shale/ configs — which after
  Phase 4 means a default init.lua, not a shalerc. contrib/shalerc.example
  stays as a shell-scripting example but is no longer the primary config
  surface, and the packaging must make that distinction obvious.
- Man pages: shale(1), shalec(1), shale-init.lua(5), shale-ipc(7). The
  last renders docs/ipc.md, so it must not drift from it — generate it
  rather than hand-writing a copy.
- Migration guide from bspwm: subject/verb table with deltas called out.
  shale is deliberately bspwm-wire-compatible enough that unmodified
  bspwm-driven polybar/waybar modules work, and the guide should be
  precise about exactly where that stops being true.

If Step 3 moved the NVIDIA validation requirement into Phase 7 as a
pre-release gate, it is part of this phase's exit test now — run it.

Exit test is docs/roadmap.md Phase 7's, verbatim: a clean Arch VM install
from the PKGBUILD alone boots to a working shale session via greetd;
someone who has never touched shale can configure it from the man pages
alone; a bspwm user can migrate their bspwmrc using only the migration
guide. The second and third are documentation-quality tests and need a
real reader, not a self-assessment. Then tag 0.1.0.
```

**Exit:** `0.1.0` tagged.

---

## Sequencing summary

```
BLOCK A — truth and close-out (do not build on a stale record)
  1. Documentation truth pass            docs only
  2. SCOPE.md governance                 unblocks overview legally
  3. Close Phase 1 gate                  NVIDIA decision
  4. Close Phase 2 gate                  automate the geometry half
  5. Close Phase 3 gate                  identity split + hotplug harness
  6. Backfill Phases 5-6, adopt bugs     ledger becomes complete

BLOCK B — Phase 4, the daily-driver layer
  7. Stage 4a  Lua VM core               largest remaining piece
  8. Stage 4b  profiles, identity, autostart
  9. Stage 4c  idle policy
 10. Stage 4d  workspace groups          hybrid virtual/split policy

BLOCK C — the feature you asked for
 11. Overview rendering spike            answers PRD open questions
 12. PRD amendment + build v1            focused monitor, group-aware

BLOCK D — later-stage UX/polish records
 13. All-monitor overview                after workspace groups
 14. Native cursor zoom                  after scaling spike
 15. Touchpad gestures                   after overview + groups
 16. Portal/OBS polish                   real PipeWire/portal validation
 17. Screenshot/clipboard wrappers       Phase 6 convenience commands
 18. Non-BSP layout PRD/spike            after scene boundary is stable

BLOCK E — ship
 19. Phase 5/6 formal close
 20. Phase 7 packaging, tag 0.1.0
```

**Why workspace groups now precede overview.** The project is not aiming
for a plain per-monitor ring UX. It needs hybrid groups where a workspace
may span both monitors or only one monitor, and where disconnect policy
parks, collapses, or explicitly moves missing-role members without losing
windows. Overview, Waybar output, and default keybinds must consume that
topology instead of freezing the raw monitor-ring model into user-facing
behavior.

**Why overview is after the Phase 4 block.** It has no hard dependency
on Lua — it uses the flat config store that Lua writes into, so it could
in principle be built after Step 6. Two things put it after Phase 4
anyway: FR-I3's switch mode needs modifier-release detection in
`keybind.c`, which Stage 4a takes ownership of (building it first means
doing that work twice), and Stage 4b's runtime profile store is what
makes the `skippy` animation profile configurable rather than
hardcoded. Workspace groups add a third reason: all-monitor overview
cannot be designed honestly until the workspace topology is real. If
overview is wanted sooner, the cheapest reorder is to run the rendering
spike immediately after Step 6 — it's read-only investigation, it de-risks
the hardest rendering requirement early, and it costs nothing to do out
of order.

## Parallelism

Steps 1, 2, and 6 are documentation-shaped and independent of each
other. Steps 3, 4, and 5 each touch code and the audit and should be
serial. Block B is mostly serial: 4b consumes 4a's provenance, 4c
consumes 4b's spawn helper, and 4d consumes 4b's monitor identity store.
The overview rendering spike can run any time after Step 6, but the
all-monitor overview design should wait for 4d.
