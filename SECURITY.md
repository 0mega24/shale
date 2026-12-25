# Security policy

This page explains which security problems in shale this policy covers, and how to report one privately.

## Supported versions

Only the latest release receives security fixes. Each fix is published as a new release.

## Report a vulnerability

Do not open a public issue for a security problem. Report it privately with
GitHub private vulnerability reporting: open the **Security** tab of the
repository and click **Report a vulnerability**.

Include:

- The shale version (`shale --version`) or commit.
- The steps to reproduce the problem.
- The impact, and a log if you have one (`shale -d -l shale.log`).

The maintainer replies after reading the report. A fix and a public advisory
follow once the problem is confirmed.

## Scope

In scope:

- The IPC socket: access by another user, or a malformed message that
  crashes shale, corrupts memory or runs commands that were not sent.
- Session lock bypass: content or input that reaches the desktop while the
  session is locked, including when the locker crashes.
- A Wayland or X11 client that crashes shale, or that receives data or input
  that belongs to another client (for example the clipboard, screen content
  or key presses) without the user's permission.

Out of scope:

- Problems in wlroots, Xwayland or other dependencies. Report them to that
  project, and tell us too if shale is affected.
- An attacker who already runs code as the same user as shale.
