# Contributing

Thank you for your interest in shale. This page explains how to propose a change and what a pull request needs. The
[code of conduct](CODE_OF_CONDUCT.md) applies to everyone. Report security problems privately, as described in
[SECURITY.md](SECURITY.md).

## Before you start

- Open an issue for a bug or a new feature; its form asks for what is needed. Agree on a feature with the maintainer before
  you write code: much of what a desktop needs belongs in a desktop shell ([out of scope](README.md#out-of-scope)).
- [AGENTS.md](AGENTS.md) lists the commands, a map of the repository, and the page to read for each topic. It is written for
  coding agents and is just as useful for people.
- To work without Nix, see the [development setup](docs/building.md#development-setup). Run `make hooks` once per clone to run
  `make check` before each push. `SHALE_SKIP_PREPUSH=1` skips that check once.

## Pull requests

- Keep each pull request to one piece of work and fill in the template. Make one commit per logical change. A small fix that
  you find on the way gets its own commit in the same pull request.
- Refactoring and formatting commits must not change behavior.
- `make check` must pass. A bug fix includes a test that fails without the fix.
- A change to the IPC or the config also updates its documentation page and its tests.
- The [code review guide](docs/review.md) describes what a reviewer looks for.
- The colors of the site, the clips and the icon come from one table in [Colors](docs/colors.md); change them there.

## Commits

Use [Conventional Commits](https://www.conventionalcommits.org/): `<type>(<scope>): <subject>`, for example
`fix(input): handle modifier-release chords correctly`.

- The subject is imperative, lowercase, without a final period, and under 72 characters.
- The scope is the part that changes, such as `ipc`, `tree`, `render`, `input`, `config`, `build` or `docs`.
- A body, if there is one, explains why.

| Type | Use for |
|---|---|
| `feat`, `fix`, `perf` | New behavior, a bug fix, a speed improvement |
| `refactor`, `test`, `docs` | Code changes without a change in behavior, tests only, docs or comments only |
| `build`, `ci`, `chore` | Build and dependencies, CI, everything else |

## Sign-off and AI

Each commit has a `Signed-off-by` line (`git commit -s`). It certifies that you may submit the change under the project's
license, as described in the [Developer Certificate of Origin](https://developercertificate.org/).

Work with AI tools is welcome. Say so in the pull request, and read and test every line before you submit it: you are
responsible for it.

Shale is developed with AI coding agents, and the maintainer reviews every change. The maintainer's commits and those of these
agents are exempt from the sign-off line and the AI note.
