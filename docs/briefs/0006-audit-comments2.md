# 0006 audit-0006: comment quality (second reviewer)
Goal: find comments that make the C code harder to review. Placement is covered by brief 0005; do not repeat it.
Files to read: /home/omega24/projects/shale src/*.c src/*.h src/ipc/* shalec/*.c test/*.c; .wiki/reference/STYLE_GUIDE.md.
Find: (1) stale comments: names, files, phases or tools that no longer exist (e.g. shale-hkd, sxhkd, docs/ipc.md, SCOPE.md, roadmap phases, "Stage 4x") or that contradict the code next to them; (2) comments that only restate the code; (3) commented-out code; (4) TODO/FIXME/XXX/HACK inventory; (5) comments in the wrong style for STYLE_GUIDE.md (e.g. // vs /* */, capitalization, wording); (6) missing comments where a reviewer needs one: non-obvious lifetime/ownership rules, listener teardown order, magic numbers.
Output (last message, you are read-only): table file:line | category | comment (first 60 chars) | problem | proposed fix (delete, reword to "...", move). Counts per category and file. Limit category 6 to the 30 most important.
Constraints: read-only; working tree has uncommitted user changes; no build. ASD-STE100 style.
Done when: all .c/.h files in those folders scanned (state count); each row checked in context.
