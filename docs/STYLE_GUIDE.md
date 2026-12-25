# Style guide

Each rule names the command that holds it. The others are for the review.

## Words

One word for each thing, in code, docs and messages.

| Word | Meaning | Not |
|---|---|---|
| monitor | What a person sees. Shale remembers it by its identity, also while unplugged. It has a name | `screen`, `mon`, `role` |
| output | Only in code: the object of wlroots, and the parts of Wayland with this name. A text says monitor | |
| workspace | What a number key shows. It has one subspace or more | `group` |
| subspace | The part of a workspace for one monitor, with its own tiled windows | `section`, `desktop`, `desk` |
| window | One app window, Wayland or X11 | `tl` |
| node | A cell of the split tree, or a split. Nothing else | |

- `struct shale_toplevel` is the part of a window that Wayland or X11 has: its surface and what is drawn. Core and all texts say window.
- A client is a program that is connected to a socket of shale. It is not a window.
- A window has a level (`below`, `normal`, `above`). A bar or a wallpaper is a layer surface. The scene has layers of its own.
- A **cell** is a node without children. A **slot** is an empty cell that the next window takes, and a **spacer** one that stays empty.
- A window is **minimized** by a flag, and **protected** when a command does not close it. **Locked** is only the session.
- A monitor is **asleep** or awake, and its **connector** is where the cable is.
- A **bind** has a key; a **chain** and a **table** have more than one. The Overview has a **selection**, and a small workspace in it is
  a **thumbnail**.
- `columns` is a layout, `top_bottom` in the code is a split with one child above the other.
- A protocol keeps its own words in the file that has them in its name: `toplevel` in `toplevel_drag.c`, all of them in
  a file `*_protocol.c`.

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
- A static function has no `shale_` and at least two words: `find_subspace`. One word cannot be searched for.
- A value of an enum starts with `SHALE_`.
- A parameter has the name of its type: `server`, `window`, `subspace`, `monitor`, `node`, `output`.

`make names` holds the "Not" columns above for all of `src/`, and the first three rules for `src/core/` and `src/events/`. The
other folders are older than those three: a function there gets such a name when it is written again.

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

- A source file starts with the SPDX line of its license, after `#!`. `make licenses` finds one without it.
- Return early. No new `goto`.
- No ternary in a ternary: write `if` and `else`.
- Merge a copy only when both must always do the same. `make dupes-check` has a cap on copied code.
- `shale_log_error`, `_warn`, `_info` and `_debug` write the log. `wlr_log()` is for wlroots.
- `shale_xcalloc`, `shale_xmalloc` and `shale_xrealloc` get memory in `src/`. They end shale when there is none,
  because no caller could go on.
- `static_assert` for what the compiler can know, `assert` for what only a bug can break, never for input of a user or
  a client. Behavior has a [test](testing.md).
