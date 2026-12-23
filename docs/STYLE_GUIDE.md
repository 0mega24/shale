# Style guide

Each rule names the command that holds it. The others are for the review.

## Words

One word for each thing, in code, docs and messages.

| Word | Meaning | Not |
|---|---|---|
| screen | A display that shale remembers by its identity, also while unplugged. It has a name | `monitor`, `mon`, `role` |
| output | Only the display of wlroots and its settings | |
| workspace | What a number key shows. It has one section or more | `group` |
| section | The part of a workspace for one screen, with its own tiled windows | `desktop`, `desk` |
| window | One app window, Wayland or X11 | `toplevel`, `tl` |
| node | A cell of the split tree, or a split. Nothing else | |

- A client is a program that is connected to a socket of shale. It is not a window.
- "Layer" alone says nothing. A window has a stack level (below, normal, above). A bar is a layer surface. SceneFX
  draws scene layers.
- A protocol keeps its own words in the file that has them in its name: `toplevel` in `toplevel_drag.c`.

## Names

| Verb | Meaning | Not |
|---|---|---|
| `update` | Calculate the own state again from its inputs, now | `sync`, `refresh`, `reconcile`, `rebase`, `ensure`, `note` |
| `apply` | Write known values to the scene or to a client | `reapply`, `reconfigure` |
| `schedule` | Do it when the current event is done, or on the next frame | `kick` |
| `init`, `finish` | A subsystem starts and ends | |
| `create`, `destroy` | An object on the heap | |
| `clear` | Empty a store that stays in use | |
| `find` | The result can be NULL or 0 | |
| `get` | Cannot fail | |
| `is`, `has`, `can` | Returns a bool and changes nothing | |
| `handle_<event>` | A listener | |
| `for_each` | Calls a function for each object | |

- A public function is `shale_<object>_<verb>`, with a detail after it if needed: `shale_window_set_box`.
- A static function has no `shale_` and at least two words: `find_section`. One word cannot be searched for.
- A value of an enum starts with `SHALE_`.
- A parameter has the name of its type: `server`, `window`, `section`, `screen`, `node`, `output`.

`make names` holds the "Not" columns above and the first three rules, for each file in a folder of `src/`. The files
directly in `src/`, `src/config/` and `src/ipc/` are older than the rules. Their code gets the new names when it moves
to a folder, or it leaves with the [workspace model](roadmap.md#stages). Do not rename it before.

## Format

`make fmt` formats, and `make fmt-check` fails on a difference (`.clang-format`). The order of the includes is yours.

`make lint` runs clang-tidy, and `make analyze` adds the static analyzer. Every warning is an error: fix the code. A
`NOLINTNEXTLINE(<check>)` with its reason is only for a false positive, or for a signature that the code does not own.

## Comments

A comment says why, in one or two lines and full sentences. It describes the code as it is, not how it was before. A
longer reason goes in [the architecture page](architecture.md), with a short pointer in the code. Keep each reason for
safety: the order of a teardown, a workaround for a protocol, a cause that is not proven.

### Definition blocks

A definition block is a run of members without a blank line: the fields of a struct or union, the values of an enum,
or `static` and `const` objects of a file. `make comments` holds these rules:

- In one block, every member has a comment above it, or none has.
- A member with a comment above it has a blank line before and after it.
- A note on one member goes at the end of its line, within 100 columns, and does not wrap.
- A longer note goes above the whole struct, enum or run of constants.

Function bodies and initializers are free.

## Code

- Return early. No new `goto`.
- No ternary in a ternary: write `if` and `else`.
- Merge a copy only when both must always do the same. `make dupes-check` has a cap on copied code.
- `shale_log_error`, `_warn`, `_info` and `_debug` write the log. `wlr_log()` is for wlroots.
- `shale_xcalloc`, `shale_xmalloc` and `shale_xrealloc` get memory in `src/`. They end shale when there is none,
  because no caller could go on.
- `static_assert` for what the compiler can know, `assert` for what only a bug can break, never for input of a user or
  a client. Behavior has a [test](testing.md).
