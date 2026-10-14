# Shale wiki

Start with [MASTER.md](MASTER.md). It alone records current scope, status, debt,
work order and gates. Do not update old plans as parallel status ledgers.

- [Reference](reference/README.md): API contracts and operating/design guidance.
- [Research](research/README.md): pinned upstream implementation studies.
- [Archive](archive/README.md): superseded plans, audits and historical evidence.
- [Audit inventory](evidence/audit-inventory.md): review coverage and method.
- [Migration manifest](migration-manifest.json): original paths and hashes.

The project wiki lives in `shale/.wiki` relative to the research workspace.
The workspace's `.wiki` symlink points here. Raw workspace logs/screenshots are
preserved outside the repository in `research-artifacts/2026-09/`.

The authoritative master lives in `~/Vault/Projects/Shale research/Master record.md`.
`MASTER.md` is its repository snapshot, not a separately editable plan. Refresh it
with `python3 scripts/sync-wiki-master.py`; check alignment with `--check`.
