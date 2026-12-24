# Contributing

Thank you for your interest in shale. The [code of conduct](CODE_OF_CONDUCT.md) holds for everyone. Report a security
problem in private, as [SECURITY.md](SECURITY.md) says.

## Before you start

- A bug or a new feature starts with an issue, and its form asks for what is needed. Agree on a feature before you write
  code: much of what a desktop needs belongs in a shell ([out of scope](README.md#out-of-scope)).
- [AGENTS.md](AGENTS.md) has the commands, the map and the page to read for each topic. It is for people too.
- Without Nix, see [building](docs/building.md#work-on-shale). `make hooks`, once for each clone, runs `make check` before
  each push. `SHALE_SKIP_PREPUSH=1` skips it once.

## Pull requests

- One large piece of work, with the template filled in, and one commit for each real change. A small fix that you find on
  the way is a commit of its own in it. A commit that refactors or reformats changes no behavior.
- `make check` passes. A bug fix has a test that fails without it.
- A change of the IPC or the config changes its page and tests too.
- The [review](docs/review.md) says what a reviewer looks for.

## Commits

[Conventional Commits](https://www.conventionalcommits.org/): `<type>(<scope>): <subject>`, for example
`fix(input): handle modifier-release chords correctly`.

- The subject is imperative, in lowercase, without a period, and under 72 characters.
- The scope is the part that changes, such as `ipc`, `tree`, `render`, `input`, `config`, `build` or `docs`.
- A body, if there is one, says why.

| Type | For |
|---|---|
| `feat`, `fix`, `perf` | new behavior, a bug, speed |
| `refactor`, `test`, `docs` | code without a change of behavior, only tests, only docs or comments |
| `build`, `ci`, `chore` | build and dependencies, CI, the rest |

## Sign-off and AI

Each commit has a `Signed-off-by` line (`git commit -s`). It says that you may submit the change under the license, as in
the [Developer Certificate of Origin](https://developercertificate.org/).

Work with AI tools is welcome. Say so in the pull request, and read and test every line first: you answer for it.

The project itself is made with AI coding agents under the review of the owner. The commits of the owner and of these
agents need neither the line nor the note.
