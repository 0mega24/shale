# shale: entry file for contributors and coding agents

Shale is a tiling Wayland compositor on wlroots 0.20 and SceneFX 0.5 (C, Meson, Lua config).
`shale` owns windows, input, scene and IPC. `shalec` is its client. The shell is another repo.

## Where to go

| Task | Read |
|---|---|
| What is next, and why | `docs/roadmap.md`, then `bd ready` or GitHub Issues |
| Change code | `docs/STYLE_GUIDE.md`, `docs/architecture.md` |
| Change IPC or config | `docs/ipc.md`, `docs/stream.md`, `docs/configuration-and-features.md` |
| Build, run, test | `docs/building.md`, `docs/testing.md`, `make help` |
| Review or merge | `docs/review.md` |
| A tool misbehaves | `docs/known-issues.md` |

`src/` compositor, `shalec/` client, `protocol/` XML, `test/` tests, `scripts/` checks and tools,
`contrib/` session files, `subprojects/` pinned dependencies (wraps only).

## Commands

```sh
make build        # debug build (make enters nix develop when needed)
make test         # unit and headless contracts
make check        # merge gate, also the pre-push hook
make check-full   # plus contracts, analyzer and sanitizers
```

One suite: `make test-unit`. A bare `meson test` logs your secrets (`docs/testing.md`). With
`no DRM FD available`, set `WLR_RENDERER_FORCE_SOFTWARE=1`. Agents never start a real session
(`make run-release`) and never test input against a live one: run headless or nested.

## Rules

- One folder has one job. One fact has one home. Each step ends at a check.
- One topic is one branch and one pull request, open for a day at most. A refactor changes no
  behavior and edits no contract test. Commits: CONTRIBUTING.md.
- Delete what nobody uses: git keeps it. A removal takes everything with it: code, options, tests,
  docs, dependencies.
- A fix is caught by a test. Prefer a row in a table or a random step to a new file. No unit test
  per function.
- Change a contract (IPC, config) together with its doc and tests.
- wlroots and SceneFX stay upstream, except for a patch that the decision record names. No forks,
  no full-damage workarounds. Pins are tags or commits.
- A claim about speed has a number before and after, from the same machine.
- Optional behavior is off by default.
- A new dependency needs the maintainer's yes.
