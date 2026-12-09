# Security policy

## Supported versions

Shale is before its 0.1 release. Only the latest commit on `main` gets
security fixes.

## Report a vulnerability

Do not open a public issue for a security problem. Report it privately with
GitHub private vulnerability reporting: open the **Security** tab of the
repository and click **Report a vulnerability**.

Include:

- The shale version (`shale --version`) or commit.
- The steps to reproduce the problem.
- The effect, and a log if you have one (`shale -d -l shale.log`).

You get an answer when the maintainer has read the report. A fix and a
public advisory follow when the problem is confirmed.

## Scope

These problems are security problems:

- The IPC socket: access by another user, or a malformed message that
  crashes shale, corrupts memory or runs commands that were not sent.
- Session lock bypass: content or input that reaches the desktop while the
  session is locked, also when the locker crashes.
- A Wayland or X11 client that crashes shale, or that gets data or input that
  belongs to another client (for example the clipboard, screen content or key
  presses), without the user's permission.

These are not security problems for this project:

- Problems in wlroots, SceneFX, Xwayland or other dependencies. Report them
  to that project. Tell us too if shale is affected.
- An attacker who already runs code as the same user as shale.
