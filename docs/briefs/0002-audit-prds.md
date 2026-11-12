# 0002 audit-prds: root PRDs and plans against the code
Goal: one status table per planning document.
Files to read: prd-lua-config-core.md, plan-lua-config-core.md, prd-hybrid-workspace-groups.md, plan-hybrid-workspace-groups.md, prd-native-zoom.md, prd-overview-mission-control.md, docs/whats-next-plan-2026-08-06.md. Also .wiki/MASTER.md section "Unified scope and deferred feature ledger" to map items to F-NN / TD-NN ids. Then src/, test/, contrib/ for evidence.
Output, REPORT = /tmp/claude-1000/-home-omega24-projects-shale/52103d40-1c90-4c6a-bb50-e192291273b9/scratchpad/briefs/0002.report.md:
1. Per document: a table of each requirement / plan step / milestone: short id (e.g. LUA-R3, HWG-P2.1) | requirement | status | evidence file:line | remaining work | acceptance check | related MASTER id (TD/F) if any.
2. Per document: one line on whether it is superseded, still the active spec, or partly absorbed into MASTER.md.
3. Contradictions between a document and MASTER.md.
Done when: every numbered requirement, phase and plan step in the seven files has a row.
Constraints (all briefs):
- Read-only audit. Do not edit, move, format or revert any file in the repo. The working tree has uncommitted user changes; leave them.
- Do not build or run tests. Evidence is code: file:line (or test name, or a grep result).
- Status per item: done | partial | not started | unclear. "done" needs code evidence; doc claims alone are not evidence.
- For each item that is not done: write one short acceptance check (a command, test name, or observable behavior) that would prove it done.
- Write in ASD-STE100 style: short sentences, no filler.
- Write the report to the path named below (Markdown). If you cannot write there, put the full report in your last message.
