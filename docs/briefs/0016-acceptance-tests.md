# 0016 docs-tah.3b: name a test in each open bd task
bd: shale-tah.3 (last acceptance item: every open bd task names its test)
Goal: Write a bd script that gives each task below a named test in its acceptance criteria. Do not run it.
Tasks: shale-y41.1 shale-y9w.6 shale-43k.6 shale-y9w.1 shale-43k.4 shale-43k.1 shale-43k.2 shale-bf9.8 shale-bf9.9 shale-bf9.6 shale-bf9.7 shale-bf9.3 shale-bf9.4 shale-bf9.5 shale-bf9.2 shale-mux.8 shale-bf9.16 shale-y41.5 shale-y41.2
Files to read: `bd --readonly show <id>` for each task; test/meson.build (registered test names); `ls test/ test/contract/`; docs/release-checklist.md (hardware gate names); docs/testing.md.
Do: for each task, pick the test that will prove it:
- an existing registered test (exact meson name, for example `test_parser` or `contract`), or
- a new test with a concrete name and file (for example `test_ipc_queue` in test/test_ipc_queue.c, or a fragment test/contract/framing.sh in the `contract` test), or
- for hardware-only tasks: the release-checklist gate by heading, plus the closest automated test.
Write docs/briefs/0016-bd.sh: one `bd update <id> --acceptance "<old acceptance text>; test: <name> (<file>)"` per task. Keep the old text exactly; only append. Quote safely for bash.
Constraints: write only docs/briefs/0016-bd.sh and docs/briefs/0016.report.md. Do not run bd write commands (use `bd --readonly`). Do not edit source or tests. Do not start other agents.
Done when: `bash -n docs/briefs/0016-bd.sh` passes; the script has exactly 19 `bd update` lines; each named existing test appears in test/meson.build (show `grep -c` per name in the report).
Report: docs/briefs/0016.report.md: a table id | test name | new or existing | why (one line).
