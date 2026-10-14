# Wayland protocol evidence

The [58-entry catalogue](../../reference/wayland-protocols.md) describes each purpose, rationale, implementation policy, source surface and remaining acceptance. The [master record](../../MASTER.md#daily-driver-remediation-plan) owns scope and status.

Each WL-NN.txt records the targeted test for that inventory entry. WL-31-input.txt adds actual client/server relative-pointer payload and routing evidence; WL-20-startup.txt covers the Xwayland startup-command path alongside the plain-start contract. [first-batch.txt](first-batch.txt) retains the earlier 34-test stage. [completion.txt](completion.txt) records the final **79/79** suite, source/test hashes and dependency identities. Every one of the 58 entries now has a dedicated WL-NN.txt file; some entries share a client workflow and do not constitute independent conformance tests.

These are automated headless results, not protocol conformance certification or physical release acceptance. A global's appearance alone does not demonstrate implementation. Follow each catalogue entry's remaining acceptance, including lifecycle, permissions and actual application/hardware behavior.

Replay from the repository:

- meson compile -C build
- meson test -C build --suite shale:unit --suite shale:contract --print-errorlogs
- meson test -C build wayland_primary --print-errorlogs (replace with the recorded test name for a targeted replay)
- python3 scripts/sync-wayland-catalogue.py --check
- python3 scripts/check-wiki.py

Script contracts declare their binary dependencies so targeted runs rebuild the code under test. The protocol wire client exercises real messages/FD transfers and asserts behavior; its source explains individual cases. The output_modes unit inspects prepared backend state while deliberately rejecting the backend test, and does not claim successful hardware modesetting.

Update the vault-owned wayland-protocols.json first, regenerate repository/vault references with scripts/sync-wayland-catalogue.py, and commit code, protocol-specific tests/docs and the corresponding raw evidence together.

The catalogue includes per-entry Conventional Commit references. Existing supported protocols have verification commits; new/fixed integrations have code commits. Unsupported headless backend feedback is explicitly identified in the gamma/export/sync/lease/tearing records and must not be read as successful physical execution. Historical first-batch commit IDs predate local evidence-header sanitization; use the final source/test manifest for the current branch.
