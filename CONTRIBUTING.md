# Contributing

Thank you for your interest in shale. Read this page before you open a pull
request. All contributors must follow the [code of conduct](CODE_OF_CONDUCT.md).
Report security problems privately, as [SECURITY.md](SECURITY.md) tells.

## Before you start

- For a bug, open an issue with the bug form.
- For a new feature, open an issue with the feature form first. Shale has a
  fixed scope (see [the features](docs/features.md), "Out of scope"). Agree on
  the scope before you write code.
- Read [docs/STYLE_GUIDE.md](docs/STYLE_GUIDE.md) and the code near your change.

## Build and test

`make help` lists every target. `make` enters `nix develop` when Nix is
available. Without Nix, see [docs/building.md](docs/building.md).

```sh
make hooks           # once per clone: the pre-push hook runs make check
make build           # debug build
make test            # unit and headless contract suites
make check           # the merge gate: format, lint, docs and unit tests
make fmt             # format C and Nix files
```

- Every bug fix adds a regression test. Register new tests in `test/meson.build`.
- A change to an IPC verb or JSON shape also changes [docs/ipc.md](docs/ipc.md).
  A change to a config key also changes
  [docs/configuration-and-features.md](docs/configuration-and-features.md).
- `make check` must pass before you push.

## Commit messages

This repo uses [Conventional Commits](https://www.conventionalcommits.org/):

```
<type>(<scope>): <subject>
```

- `<subject>` is imperative, lowercase, no trailing period, under ~72 chars.
- `<scope>` is the part of the tree touched: `ipc`, `tree`, `render`,
  `input`, `config`, `build`, `docs`, `ci`, or similar. Omit it only when a
  change truly spans everything (e.g. `init: initial scaffold`).
- Body (optional, blank line after the subject) explains *why*, not *what*
  — the diff already shows what changed.

### Types

| Type | Use for |
|---|---|
| `init` | first commit of a new component or the repo itself |
| `feat` | new behavior |
| `fix` | bug fix |
| `docs` | documentation only (`docs/`, `README.md`, comments) |
| `refactor` | code change with no behavior change |
| `test` | adding or fixing tests only |
| `chore` | build config, tooling, dependency pins, `.gitignore` |
| `ci` | CI pipeline changes |

### Examples

```
init: initial scaffold
docs(ipc): add subscribe event wire format
feat(tree): implement node rotate and transpose
fix(input): handle modifier-release chords correctly
chore(build): pin scenefx to a newer upstream commit
```

## Sign-off (DCO)

Every commit must have a `Signed-off-by` line. It certifies that you wrote the
change or have the right to submit it under the project license, as the
[Developer Certificate of Origin](https://developercertificate.org/) tells.
Use `git commit -s` to add the line.

The project owner does not add this line. The owner's commits and the
project's own agent pull requests use a subject line only.

## AI-assisted contributions

AI-assisted contributions are welcome. The author must read and test every
line before submitting it, and must say in the pull request that AI tools
helped. The author is responsible for the change, the same as for any other
change.

The project itself is developed with AI coding agents under the owner's
review. The owner's commits and the project's own agent pull requests do not
need the AI note.

## Pull requests

- One topic per pull request.
- Fill in the pull request template: what changed, why, and how you tested it.
- Keep the change small. Do not mix refactors or reformats with behavior changes.
