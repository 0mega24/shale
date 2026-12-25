# Style guide

This guide sets the words, names, prose and code style for shale's code, docs and messages. A rule that a make target
enforces names that target; reviewers check the rest.

## Words

Each of shale's own concepts has one name, used the same way in code, docs and messages. The "Not" column lists names that
`make names` rejects in `src/`. The words around these names are ordinary English: this table does not replace standard terms
such as screenshot, GPU or default.

| Word | Meaning | Not |
|---|---|---|
| monitor | A display that a person sees. Shale recognizes it by its identity (make, model and serial number), also while it is unplugged. It has a name | `screen`, `mon`, `role` |
| output | Code only: the wlroots object, and the Wayland interfaces with this name. Docs and messages say monitor | |
| workspace | A group of windows that you switch to as a whole, for example with a number key. It has one subspace or more | `group` |
| subspace | The part of a workspace on one monitor, with its own tiled windows and layout | `section`, `desktop`, `desk` |
| window | One application window, Wayland or X11 | `tl` |
| node | A cell of the split tree, or a split. Nothing else | |

### Glossary

The other terms that docs and messages use for shale's concepts:

| Term | Meaning |
|---|---|
| tree layout | The default layout. Each new window splits the space of an existing tile, and the splits form a tree. |
| columns layout | Also "scrolling columns" at first mention. Each window gets a column in a strip that can extend past the monitor and scrolls to the focused column. "Row" is used only for the tab row. |
| canvas | A layout whose windows sit on a surface larger than the monitor. Never "plane" or "board". |
| view | The part of a canvas that a monitor shows. You pan it to reach other windows. |
| tile | A tiled window's place in a layout. |
| spanning workspace | A workspace that covers several monitors as one area (`layout.span`). |
| Overview | Always capitalized: "the Overview". A full-screen display of all workspaces, with live previews of their windows. |
| thumbnail | A workspace in the Overview. |
| card | A window in the Overview. Not for GPUs. |
| scratchpad | A window that one key shows above all others and hides again, such as a drop-down terminal. |
| private window | A window that shale hides or blacks out in supported captures, while you still see it on the monitor. |
| capture | The general word for a screenshot, a recording or screen sharing. Never "picture". |
| desktop shell | "Desktop shell" at first use, then "shell": the bar, launcher and notifications, which shale does not draw. Lattice, capitalized, is a separate project. |
| default config | The built-in config that shale uses without one of your own (`contrib/init.lua`). `extendFirstConfig` keeps its code name. |
| key binding | Also "binding": keys bound to an action. "Shortcut" is fine in running text. |
| setting | A name that `config()` accepts. |
| hook | A Lua function that `on()` registers and shale calls after a change in the session. |
| Lua plugin | A folder of Lua that one `plugin()` line enables. Shale has no interface for compiled plugins. |
| example | A file in `contrib/examples` that adds one feature and its keys. |
| flag | A per-window on/off state such as sticky, protected, marked or minimized. |
| window state | Tiled, floating, fullscreen or maximized. |
| event stream | The Unix socket that sends the full state, then every change, and accepts commands. IPC means `shalec` plus the event stream. |
| full state | Everything the event stream sends first. Not the same as Status, the maturity of a release. |
| unplug, reconnect | What happens to a monitor's cable. Never "replug" or "come home". |
| application | In prose. "App ID" is a term; "client" is only for protocol matters; "program" is for command-line programs. |

### In code

- `struct shale_toplevel` is the part of a window that Wayland or X11 provides: its surface and what is drawn. The core and
  all docs say window.
- A client is a program connected to one of shale's sockets. It is not a window.
- A window has a level (`below`, `normal`, `above`). A bar or a wallpaper is a layer surface. The scene has layers of its own.
- A **cell** is a node without children. A **slot** is an empty cell that the next window fills, and a **spacer** is an
  empty cell that stays empty.
- A window is **minimized** by a flag, and **protected** when a command does not close it. **Locked** applies only to the
  session.
- A monitor is **asleep** or awake, and its **connector** is the port its cable is plugged into.
- A **bind** has one key; a **chain** and a **table** have more than one. The Overview has a **selection**, and a workspace in
  it is a **thumbnail**.
- `columns` is a layout; `top_bottom` in the code is a split with one child above the other.
- A protocol keeps its own words in the file named after it: `toplevel` in `toplevel_drag.c`, and all of them in a
  `*_protocol.c` file.

## Prose

Docs, messages and help strings are written in the voice of an experienced maintainer: natural, precise and calm.

- **Use idiomatic English.** Prefer possessives and compound nouns ("the monitor's identity", "NVIDIA GPU") to chains of "of".
- **Open each page with what it covers and for whom**, in one or two sentences. Then state what the reader gets or sees, and
  only after that how it works.
- **Write one idea per sentence**, at most about 25 words. A bullet is one or two sentences; longer ones become lists,
  subsections or tables.
- **Use concrete verbs**: select, apply, ignore, reject, return. Avoid vague verbs such as takes, gets, holds or goes when they
  are not literal.
- **Define a shale term at its first use on a page.** Keep internals such as card or xwm out of user pages unless they are
  needed.
- **Headings name the topic or the task**, such as "Install" or "Reload the config". No riddles such as "Later".
- **State limits plainly and once**: the hardware, and what was not tested. No apologies and no reassurance.
- **Table entries stand alone.** No "the same" or "the other one", and every column has a header.
- **No hype, jokes, emoji, em-dash chains or "not X but Y".** Do not make a page longer without need.
- **Keep reference precision**: every default, unit, range, exception and warning.
- **Mechanics.** US spelling. Shale has a capital at the start of a sentence and is lowercase inside one. Code identifiers,
  commands, settings, events and file names stay exactly as in the code.

## Names

| Verb | Meaning | Not |
|---|---|---|
| `update` | Recompute the object's own state from its inputs, immediately | `sync`, `refresh`, `reconcile`, `rebase`, `ensure`, `note` |
| `apply` | Write known values to the scene or to a client | `reapply`, `reconfigure` |
| `schedule` | Run it when the current event is done, or on the next frame | `kick` |
| `init`, `finish` | Start and end a subsystem | |
| `create`, `destroy` | Allocate and free an object on the heap | |
| `clear` | Empty a store that stays in use | |
| `find` | Look up something; the result can be NULL or 0 | |
| `get` | Return something; cannot fail | |
| `is`, `has`, `can` | Return a bool and change nothing | |
| `handle_<event>` | A listener | |
| `for_each` | Call a function for each object | |

- A public function is `shale_<object>_<verb>`, followed by a detail if needed: `shale_window_set_box`.
- A static function has no `shale_` prefix and at least two words, such as `find_subspace`, because a one-word name cannot be
  searched for.
- An enum value starts with `SHALE_`.
- A parameter is named after its type: `server`, `window`, `subspace`, `monitor`, `node`, `output`.

`make names` enforces the "Not" columns above in all of `src/`, and the first three rules in `src/core/` and `src/events/`.
The other folders predate those three rules: a function there gets a conforming name when it is rewritten.

## Format

`make fmt` formats the code, and `make fmt-check` fails on any difference from `.clang-format`. The order of includes is up
to you.

`make lint` runs clang-tidy, and `make analyze` adds the static analyzer. Every warning is an error: fix the code. A
`NOLINTNEXTLINE(<check>)` with its reason is allowed only for a false positive, or for a signature that the code does not own.

## Comments

A comment explains why, in one or two lines of full sentences. It describes the code as it is, not how it was before. A
longer reason goes in [the architecture page](architecture.md), with a short pointer in the code. Always keep a reason that
protects safety: the order of a teardown, a protocol workaround, a cause that is not proven.

### Definition blocks

A definition block is a run of members without a blank line: the fields of a struct or union, the values of an enum, or a
file's `static` and `const` objects. `make comments` enforces these rules:

- In one block, either every member has a comment above it, or none has.
- A member with a comment above it has a blank line before and after it.
- A note on one member goes at the end of its line, within 100 columns, and does not wrap.
- A longer note goes above the whole struct, enum or run of constants.

Function bodies and initializers are exempt.

## Code

- A source file starts with the SPDX line of its license, after any `#!` line. `make licenses` finds files without it.
- Return early. No new `goto`.
- No nested ternary: write `if` and `else`.
- Merge two copies only when both must always do the same. `make dupes-check` caps the amount of copied code.
- `shale_log_error`, `_warn`, `_info` and `_debug` write the log. `wlr_log()` is for wlroots.
- `shale_xcalloc`, `shale_xmalloc` and `shale_xrealloc` allocate memory in `src/`. They end shale when memory runs out,
  because no caller could continue.
- Use `static_assert` for what the compiler can check, and `assert` for what only a bug can break; never for input from a user
  or a client. Behavior has a [test](testing.md).
