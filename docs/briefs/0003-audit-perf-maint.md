# 0003 audit-perf-maint: performance plans, maintainability and source map
Goal: (a) status of every planned item in docs/performance-*.md; (b) top maintainability problems; (c) a source structure map.
Files to read: docs/performance-*.md (skip the .json data except to confirm numbers), .wiki/MASTER.md TD-17..TD-25 (for context only, do not re-audit them), .wiki/reference/architecture.md, src/, test/, test/meson.build, meson.build.
Output, REPORT = /tmp/claude-1000/-home-omega24-projects-shale/52103d40-1c90-4c6a-bb50-e192291273b9/scratchpad/briefs/0003.report.md:
1. Performance: table of each proposed/planned optimization or follow-up: id (PERF-N) | item | source doc:line | status | evidence file:line | acceptance check (measurable where possible).
2. Source map: each src/*.c|h with line count and a one-line ownership statement; group by subsystem. Flag files with no clear owner or mixed ownership.
3. Maintainability top 15, ranked by cost: largest files and functions (wc -l, longest functions with file:line), duplicated code blocks (file:line pairs), source files with no unit/contract test touching them, tests that exist but are not registered in test/meson.build, unclear ownership (globals or struct fields written from many files: name the files). Each: problem | evidence file:line | proposed slice | acceptance check | related TD id.
Done when: all three sections exist and every docs/performance-*.md file is cited at least once.
Constraints (all briefs):
- Read-only audit. Do not edit, move, format or revert any file in the repo. The working tree has uncommitted user changes; leave them.
- Do not build or run tests. Evidence is code: file:line (or test name, or a grep result).
- Status per item: done | partial | not started | unclear. "done" needs code evidence; doc claims alone are not evidence.
- For each item that is not done: write one short acceptance check (a command, test name, or observable behavior) that would prove it done.
- Write in ASD-STE100 style: short sentences, no filler.
- Write the report to the path named below (Markdown). If you cannot write there, put the full report in your last message.
