# 0012 docs-tah.3: release plan to a semi-public 0.1
bd: shale-tah.3
Goal: Write the release plan. MASTER.md content that is still current moves into these files. After this job, MASTER.md is history only.
Work in: ../shale-0012 (branch docs-0012). Commit there in focused Conventional Commits (subject line only, no AI trailers). Do not push.
Files to read:
- AGENTS.md, docs/README.md, docs/testing.md, docs/wayland-protocols.json (do not read all of docs/wayland-protocols.md; use the JSON).
- ~/projects/shale-wiki/MASTER.md: "Current implementation and validation", "Technical debt backlog" (TD headings only, plus the body of each TD that is still open in bd), "Unified scope and deferred feature ledger", "Fix order and gates before more features", "Manual/hardware release matrix".
- `bd list --all --json` (use `bd --readonly`; do not change bd) and `bd dep tree shale-y41` for the release gates.
- `git log --oneline` (414 commits, no tags).
Write:
1. docs/roadmap.md: status in 5 lines; milestones M1..Mn to 0.1 (semi-public: other people can install, run and file bugs). Each milestone: goal, exit test, and its bd ids (only ids that exist). Order follows the bd dependency graph. Add a section "Decision record" with one dated entry (2026-11-12): MASTER.md retired into these files.
2. docs/features.md: one short definition per user-visible feature (status: done, partial, planned, deferred), then a Wayland protocol table generated from docs/wayland-protocols.json with columns protocol, status (supported, partial, optional, not planned), notes. If a script is easier, extend scripts/sync-wayland-catalogue.py (no new dependencies).
3. docs/triage.md: severity and P0-P4 meanings (one line each, with an example from shale), which ones block a release, how a user report becomes a bd task (labels, required repro and test).
4. CHANGELOG.md (root): Keep a Changelog format, one "Unreleased" section grouped from git history by Conventional Commit type. Summarise; do not list all 414 commits.
5. docs/release-checklist.md: the steps to cut 0.1 (version bump, ./dev check --full, sanitizer run, the manual hardware pass from the MASTER.md matrix as a checkbox list, tag, CHANGELOG).
6. Add the new pages to docs/README.md.
7. docs/briefs/0012-bd.sh: a reviewed-by-orchestrator script of `bd` commands (do not run it): re-slice tasks that are bigger than one session, set each milestone label (milestone:m1 ...), and list open tasks that have no named test in their acceptance criteria (one per line, as a comment). The orchestrator runs it.
Constraints: docs only; no src/, test/, CI or build changes. ASD-STE100 style (pragmatic), short sentences. Do not copy research, evidence or archive text from shale-wiki; link nothing into shale-wiki (it is private). Do not edit MASTER.md. Do not start other agents.
Done when:
  python3 scripts/check-docs.py   # passes
  bash -n docs/briefs/0012-bd.sh
  every bd id in docs/roadmap.md exists: grep -o 'shale-[a-z0-9.]*' docs/roadmap.md | sort -u | xargs -n1 bd --readonly show >/dev/null
Report: docs/briefs/0012.report.md with each command and its result lines, and open questions for the user (scope choices you could not decide).
