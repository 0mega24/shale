# 0018 build-bf9.2: behavioral gates on pull requests, with less CI waste
bd: shale-bf9.2 (TD-11). User approved the CI change on 2026-11-12.
Goal: Contracts and sanitizers block an ordinary pull request. CI runs only when it is useful.
Work in: /home/omega24/projects/shale-0018 (branch build-0018). You cannot commit: leave the changes in the working tree. The orchestrator commits.
Files to read: .github/workflows/ci.yml, dev (subcommands check, check --full, sanitize), test/meson.build (which tests can skip with exit 77, and why: grep 'exit 77' and 'SKIP' in test/), docs/testing.md.
Do:
1. Triggers: `pull_request` with types opened, synchronize, reopened, ready_for_review; jobs skip draft pull requests (`if: github.event.pull_request.draft != true`). `push` only to `main`. Keep `workflow_dispatch`.
2. `concurrency`: one group per workflow and ref; `cancel-in-progress: true` for pull requests only (not for pushes to main).
3. `paths-ignore` is not allowed on the required checks (a skipped required check blocks merge). Instead, add a first small job that detects docs-only changes (git diff of the event range, no third-party action) and lets the build, contract and sanitize jobs skip with a success result. Docs-only means: only `*.md` outside docs/ipc.md and docs/configuration-and-features.md (those are frozen contracts with gates), or files in docs/briefs/.
4. Jobs: `build` (./dev check), `contract` (./dev check --full with WLR_RENDERER_FORCE_SOFTWARE=1) and `sanitize` (./dev sanitize) on every non-draft pull request and push to main. `contract` and `sanitize` need `build` only if that saves time; otherwise run in parallel.
5. Renderer gate: a contract job must fail if renderer setup fails. After the contract run, a step reads build/meson-logs/testlog.json and fails when a test skipped for any reason other than an allow-listed missing optional package (for example Pillow). Put the logic in scripts/ci-skip-gate.py (python3 stdlib only), not inline YAML.
6. Cost: `permissions: contents: read` at the top; `timeout-minutes` per job; cache the Meson subproject package cache (subprojects/packagecache) with actions/cache keyed on hashFiles('subprojects/*.wrap'); `actions/checkout` with `fetch-depth: 0` only in the detect job; one shared pacman package list (a YAML anchor or a script), not three copies.
7. Use only actions from github (actions/checkout, actions/cache) pinned to a full commit SHA with the version in a comment.
Constraints: edit only .github/workflows/ci.yml and scripts/ci-skip-gate.py (new). No change to dev, test/ or src/ (another worker is editing dev and test/ now). No pull_request_target. No secrets. Do not start other agents.
Done when:
  python3 -c "import yaml,sys; yaml.safe_load(open('.github/workflows/ci.yml'))" (or a careful manual check if PyYAML is absent)
  python3 scripts/ci-skip-gate.py <a sample testlog.json> passes on build/meson-logs/testlog.json if one exists, and fails on a copy where you change one non-allow-listed result to SKIP
  a short table in the report: event -> which jobs run
Report: docs/briefs/0018.report.md in the worktree with each command and its result lines.
