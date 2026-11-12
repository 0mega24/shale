# 0001 audit-master: MASTER.md items against the code
Goal: one status table for every tracked item in .wiki/MASTER.md.
Files to read: .wiki/MASTER.md (all TD-NN debt items, "Daily-driver remediation plan" incl. TD-30..TD-37 and its implementation order, the F-NN ledger, the manual/hardware release matrix, "Fix order and gates"). Then src/, test/, scripts/, meson.build, .github/ as needed for evidence.
Output, REPORT = /tmp/claude-1000/-home-omega24-projects-shale/52103d40-1c90-4c6a-bb50-e192291273b9/scratchpad/briefs/0001.report.md:
1. Table: ID | title | status | evidence file:line | remaining work | acceptance check | fix-order step (1-5 from "Fix order and gates", or daily-driver step 1-6).
2. Release matrix gates: one row each, state, what is automatable vs needs hardware.
3. List of items whose MASTER.md text is stale against the code (with evidence).
Done when: every TD-NN, F-NN and release-matrix row in MASTER.md has a row in the report.
Constraints (all briefs):
- Read-only audit. Do not edit, move, format or revert any file in the repo. The working tree has uncommitted user changes; leave them.
- Do not build or run tests. Evidence is code: file:line (or test name, or a grep result).
- Status per item: done | partial | not started | unclear. "done" needs code evidence; doc claims alone are not evidence.
- For each item that is not done: write one short acceptance check (a command, test name, or observable behavior) that would prove it done.
- Write in ASD-STE100 style: short sentences, no filler.
- Write the report to the path named below (Markdown). If you cannot write there, put the full report in your last message.
