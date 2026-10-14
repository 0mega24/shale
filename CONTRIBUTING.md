# Contributing

## Commit messages

This repo uses [Conventional Commits](https://www.conventionalcommits.org/):

```
<type>(<scope>): <subject>
```

- `<subject>` is imperative, lowercase, no trailing period, under ~72 chars.
- `<scope>` is the part of the tree touched: `ipc`, `tree`, `render`,
  `hkd`, `build`, `docs`, `ci`, or similar. Omit it only when a change
  truly spans everything (e.g. `init: initial scaffold`).
- Body (optional, blank line after the subject) explains *why*, not *what*
  — the diff already shows what changed.

### Types

| Type | Use for |
|---|---|
| `init` | first commit of a new component or the repo itself |
| `feat` | new behavior |
| `fix` | bug fix |
| `docs` | documentation only (`.wiki/`, `README.md`, comments) |
| `refactor` | code change with no behavior change |
| `test` | adding or fixing tests only |
| `chore` | build config, tooling, dependency pins, `.gitignore` |
| `ci` | CI pipeline changes |

### Examples

```
init: initial scaffold
docs(ipc): add subscribe event wire format
feat(tree): implement node rotate and transpose
fix(hkd): handle modifier-release chords correctly
chore(build): pin wlroots to 0.18
```
