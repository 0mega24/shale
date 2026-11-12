# Model routing

## Project overrides
- Whole-codebase audits: Codex sol (low or medium). Terra low stopped early and reported itself incomplete (audit-0006).
- gpt-6-luna: good for diff review; weak for discovery (audit-0005 missed every target case on the first pass).

## Log
| Date | Job | Model | Result | Rework |
|---|---|---|---|---|
| 2026-11-08 | audit-0001 MASTER.md vs code | codex sol low | accepted; 4 spot-checks matched | 1 resume after user interrupt |
| 2026-11-08 | audit-0002 PRDs/plans vs code | codex sol low | accepted; coverage and verdicts checked, report 208 KB (too long) | 1 resume after user interrupt |
| 2026-11-08 | audit-0003 performance, maintainability, source map | codex sol low | accepted; 3 spot-checks matched | 1 resume after user interrupt |
| 2026-11-09 | build-0004 bd plan draft (80 tasks, dry-run import) | codex sol medium | accepted for review; deps over-serialized (2 ready tasks) | 0 |
| 2026-11-12 | audit-0005 comment placement | codex gpt-6-luna medium | accepted after rework; first pass missed all 5 split-declaration cases, rework added only the 5 given | 1 |
| 2026-11-12 | audit-0006 comment quality | codex terra low | rejected: self-reported incomplete after 58s, 6 rows | rerun on sol medium |
| 2026-11-12 | fix-0005 comment placement fix | codex terra medium | comment-only verified (gcc -fpreprocessed), 80 col ok; correctly skipped 3 false-positive rows | 0 |
| 2026-11-12 | docs-0008 CODEOWNERS + project-structure.md | codex sol medium | accepted; 685/685 files matched, all src files listed, check-wiki clean except pre-existing .config links | 0 |
| 2026-11-12 | review-0005 comment fix review | codex gpt-6-luna medium | ACCEPT, all hunks ok | 0 |
| 2026-11-12 | audit-0007 style and reviewability | codex sol low | accepted; 3 dead-export claims verified | 0 |
| 2026-11-12 | audit-0006-sol comment quality | codex sol medium | accepted; 161 findings over 96 files, 1 stale claim verified | 0 |
| 2026-11-12 | fix-0009 28 comment fixes | codex terra medium | comment-only verified; luna ACCEPT; merged 1094b40 | 0 |
| 2026-11-12 | review-0009 | codex gpt-6-luna medium | ACCEPT 28/28 | 0 |
| 2026-11-12 | build-0010 repo split (wiki, desktop out) | claude sonnet medium | accepted; all Done-when rerun, unit 23/23 | 0 |
| 2026-11-12 | build-0011 ./dev, flake, pre-push hook | claude sonnet medium | accepted after 1 rework (shared build dir across host/nix); orchestrator added hook nix fallback and docs | 1 |
| 2026-11-12 | docs-0012 release plan (roadmap, features, triage, checklist, changelog, bd script) | claude opus medium | accepted; 3 Done-when rerun; bd script ran clean (22 slices) | 0 |
| 2026-11-12 | fix-0013 popup NULL parent (bf9.15) | claude sonnet low | accepted; fail-before (exit 1) and pass-after rerun | 0 |
| 2026-11-12 | audit-0014 Minecraft cursor (bf9.16) | codex sol high | accepted as leads only; cause not confirmed; user deferred | 0 |
| 2026-11-12 | fix-0015 contract exit check (bf9.1) | claude sonnet medium | accepted after 1 rework (watchdog sleep leak, pid reuse) | 1 |
| 2026-11-12 | review-0015 | codex gpt-6-luna medium | REJECT with 2 valid shell findings; both fixed | 0 |
| 2026-11-12 | docs-0016 named acceptance tests (19 tasks) | claude haiku | accepted; old text kept as prefix (checked by script) | 0 |
| 2026-11-12 | test-0017 test harness (tah.4) | claude sonnet medium | accepted; check, test all (73 ok, 5 Pillow skips) rerun; sanitize leaks split to tah.5 | 0 |
| 2026-11-12 | build-0018 CI gates (bf9.2) | codex gpt-6.1-terra high | accepted after orchestrator fixes (force-push range, DRM allow-list); not yet run on GitHub | 0 |
| 2026-11-12 | review-0018 | codex sol medium | REJECT, 1 valid (missing xorg-xwayland), 1 overruled (DRM skip allow-list is deliberate) | 0 |
| 2026-11-12 | fix-0019 ASan leaks (tah.5) | claude sonnet low | accepted; orchestrator replaced the wlroots-internal free with test/lsan.supp | 0 |
| 2026-11-12 | fix-0021 lint baseline test/ (mux.15) | claude sonnet medium | accepted; lint test/ 0, unit 24/24, contract 73 ok/5 skip rerun; NOLINTBEGIN/END for listener signatures (clang-format wraps NEXTLINE) | 0 |
| 2026-11-12 | fix-0020 lint baseline src/ shalec/ (mux.15) | claude sonnet medium | accepted after 1 rework (server-first signatures, rebase); ./dev check, sanitize 24/24, contract 73 ok/5 skip rerun | 1 |
