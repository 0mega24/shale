# SPDX-License-Identifier: BSD-2-Clause
# The options that become init.lua, the same for NixOS and home-manager. Settings and rule options come
# from config.json, which scripts/gen-reference.py writes from the tables of the settings.
{ lib, ... }:
let
  inherit (lib) mkOption types;
  schema = lib.importJSON ./config.json;

  # `null` is "not set": shale then uses its own default.
  optional =
    type: description:
    mkOption {
      type = types.nullOr type;
      default = null;
      inherit description;
    };

  # Whole numbers are an `int` in shale; its parser refuses more than INT_MAX.
  intMax = 2147483647;
  count = types.ints.between 0 intMax;
  place = types.ints.between (-1000000) 1000000;
  offset = types.ints.between (-10000) 10000;

  hex = "#[0-9A-Fa-f]{6}([0-9A-Fa-f]{2})?";
  color = types.strMatching hex;
  typeOf =
    s:
    let
      low = lib.elemAt s.range 0;
      high = lib.elemAt s.range 1;
    in
    {
      inherit (types) bool;
      bool_auto = types.either types.bool (types.enum [ "auto" ]);
      int = if s ? range then types.ints.between (builtins.floor low) (builtins.floor high) else count;
      double = if s ? range then types.numbers.between low high else types.number;
      cursor_size = types.ints.between 8 256;
      # "false" is the bool, as in Lua.
      choice = types.enum (map (c: if c == "false" then false else c) s.choices);
      size = types.strMatching "[1-9][0-9]*%?x[1-9][0-9]*%?";
      position = types.strMatching "(-?[0-9]+|[0-9]+%),(-?[0-9]+|[0-9]+%)";
      map_size = types.strMatching "(actual|[1-9][0-9]*%?x[1-9][0-9]*%?)?";
      inherit color;
      color_or_none = types.strMatching "(${hex})?";
      # shale --check-config reads the angle.
      colors = types.strMatching "${hex}( *, *${hex}){0,7}( *, *[0-9.]+deg)?";
      # shale --check-config reads the shares.
      widths = types.strMatching "[0-9./ ]+";
      # shale --check-config reads the curve.
      curve = types.str;
      string = types.str;
      list = types.listOf (types.strMatching "[^;]+");
    }
    .${s.type};

  # `blur.enabled` is `settings.blur.enabled`.
  optionsOf =
    keys:
    lib.foldl' lib.recursiveUpdate { } (
      map (
        s:
        lib.setAttrByPath (lib.splitString "." s.key) (
          optional (typeOf s) s.help
          // {
            defaultText = lib.literalMD "not set; shale uses `${
              if s.default == "" then "\"\"" else s.default
            }`";
          }
        )
      ) keys
    );
  # A group of settings is a submodule, so an unknown name in it is refused too.
  nested =
    options:
    lib.mapAttrs (
      _: o:
      if lib.isOption o then
        o
      else
        mkOption {
          type = types.submodule { options = nested o; };
          default = { };
          description = "Settings of this group.";
        }
    ) options;
  settings = types.submodule { options = nested (optionsOf schema.settings); };
  # Shale takes these for one monitor or workspace. Which of the two a name is, only shale knows.
  scoped = types.submodule {
    options = nested (optionsOf (lib.filter (s: s ? scope) schema.settings));
  };
  # What input() takes, with the keymap of one keyboard: shale refuses the monitor of the tablets for one device.
  input = types.submodule {
    options = removeAttrs (optionsOf schema.settings).input [ "tablet_monitor" ] // {
      inherit ((optionsOf schema.settings).keyboard)
        layout
        variant
        options
        model
        rules
        ;
    };
  };

  fields = options: types.submodule { inherit options; };

  action = {
    command = optional types.str "Shell command to run.";
    lua = optional types.lines "Body of a Lua function to run instead of a command, such as `shale.run(\"node\", \"-f\", \"west\")`.";
  };
  orCommand = types.coercedTo types.str (command: {
    inherit command;
  });

  label = optional types.str "Short description of the action, for a panel that lists the key bindings, such as `Terminal`.";

  bind = fields {
    inherit (action) command lua;
    inherit label;
    while_locked = optional types.bool "Whether the binding also runs while the session is locked. Only for a single key with its modifiers.";
    repeats = optional types.bool "Whether the binding repeats while the key is held.";
    repeat_delay_ms = optional count "Delay before the first repeat, in milliseconds; 0 turns repeat off.";
    repeat_interval_ms = optional count "Time between two repeats, in milliseconds.";
  };

  hook = fields {
    on = mkOption {
      type = types.str;
      example = "window";
      description = "The kind of change to react to: `monitor`, `workspace`, `subspace`, `window`, `card`, `thumbnail`, `focus`, `stack`, `overview`, `pick_place`, `session` or `device`, or `exit` when shale exits.";
    };
    lua = mkOption {
      type = types.lines;
      description = "Body of a Lua function that receives `new` and `old`.";
    };
  };

  plugin = fields {
    enable = mkOption {
      type = types.bool;
      default = true;
      description = "Whether to load the plugin.";
    };
    src = mkOption {
      type = types.path;
      description = "Folder with an `init.lua` that returns a function.";
    };
    options = mkOption {
      type = types.attrsOf types.anything;
      default = { };
      example = {
        gap = 12;
      };
      description = "Options passed to the function that the plugin's `init.lua` returns.";
    };
  };

  rule = fields (
    {
      pattern = mkOption {
        type = types.str;
        example = "firefox:*:*";
        description = "`class`, `class:instance` or `class:instance:title`, with globs.";
      };
    }
    // lib.listToAttrs (map (r: lib.nameValuePair r.key (optional (typeOf r) r.help)) schema.rules)
  );

  monitor = fields {
    name = optional types.str "Name by which the rest of the config refers to this monitor.";
    mode = optional types.str "`WIDTHxHEIGHT` or `WIDTHxHEIGHT@RATE`.";
    position = optional (types.addCheck (types.listOf place) (
      l: lib.length l == 2
    )) "Position `[ x y ]` in the output layout.";
    scale = optional (types.numbers.between 0.5 8) "Scale factor; fractions such as 1.5 are allowed.";
    transform = optional (types.enum [
      "normal"
      "0"
      "90"
      "180"
      "270"
      "flipped"
      "flipped-90"
      "flipped-180"
      "flipped-270"
    ]) "Rotation, optionally flipped.";
    vrr =
      optional
        (types.enum [
          "off"
          "on"
          "fullscreen"
        ])
        "Variable refresh rate. `fullscreen` turns it on only while a fullscreen window is on the monitor.";
    enabled = optional types.bool "Whether the monitor is enabled.";
  };

  # At most four names, as in shale.
  monitors =
    type:
    types.addCheck (types.listOf type) (l: lib.length l <= 4)
    // {
      description = "list of at most 4 monitors";
    };
  workspace = fields {
    name = mkOption {
      type = types.str;
      description = "Name of the workspace.";
    };
    subspaces = mkOption {
      type = types.nonEmptyListOf (
        types.either (types.addCheck (monitors types.str) (l: l != [ ])) (fields {
          each = mkOption {
            type = types.enum [ "external" ];
            description = "One subspace for each external monitor that no list names.";
          };
          monitors = mkOption {
            type = monitors types.str;
            default = [ ];
            description = "Monitors for the subspace while its own monitor is disconnected, most preferred first.";
          };
        })
      );
      description = "For each subspace, a list of monitors, most preferred first: names from `monitors`, connectors, identities or `any`.";
    };
  };

  idle = fields {
    timeout_ms = mkOption {
      type = count;
      description = "Time without input before the action runs, in milliseconds.";
    };
    action = mkOption {
      type = types.str;
      example = "dim";
      description = "`dim`, `off` or a shell command.";
    };
    power = optional (types.enum [
      "battery"
      "plugged_in"
    ]) "Apply this step only on battery or only when plugged in. When not set, it applies to both.";
  };

  animation = fields {
    duration_ms = optional count "Duration in milliseconds.";
    opacity_from = optional types.number "Opacity at the start.";
    opacity_to = optional types.number "Opacity at the end.";
    scale_from = optional types.number "Scale at the start.";
    offset_dx = optional offset "Horizontal offset at the start, in pixels.";
    offset_dy = optional offset "Vertical offset at the start, in pixels.";
    curve = optional types.str "`linear`, `ease-out` or `cubic-bezier(x1,y1,x2,y2)`.";
    tracks = optional (types.listOf (
      types.enum [
        "opacity"
        "scale"
        "offset"
      ]
    )) "The properties that animate.";
  };
  animations = fields (
    lib.genAttrs [ "open" "show" "hide" "close" "geometry" ] (
      kind: optional animation "The ${kind} animation."
    )
  );

  set =
    type: example: description:
    mkOption {
      type = types.attrsOf type;
      default = { };
      inherit example description;
    };
  list =
    type: example: description:
    mkOption {
      type = types.listOf type;
      default = [ ];
      inherit example description;
    };
in
{
  options.programs.shale = {
    extendFirstConfig = mkOption {
      type = types.bool;
      default = false;
      description = "Whether to load the default config, with its key bindings, before the options here. The options here take precedence over it. Without this, a single key binding of your own removes all default key bindings.";
    };
    settings = mkOption {
      type = settings;
      default = { };
      example = {
        outer_gap = 8;
        blur.enabled = true;
      };
      description = "`config()`: the settings in docs/settings.md. A setting that is left out keeps shale's default.";
    };
    scopes = set scoped {
      desk.outer_gap = 12;
    } "`config_for()`: settings for one monitor or workspace.";
    inputs =
      set input
        {
          "type:touchpad".disable_while_typing = true;
        }
        "`input()`: `settings.input` for one input device, selected by its identity, its name, or `type:` followed by its type. A keyboard can have its own keymap.";
    mirrors = set types.str {
      HDMI-A-1 = "primary";
    } "Mirrored monitors: each monitor named here shows the image of the given monitor.";
    scratchpads = set types.str {
      notes = "ghostty -e nvim ~/notes.md";
    } "The command that starts each named scratchpad.";
    layerAnimations =
      set types.str
        {
          "quickshell-*" = "none";
        }
        "Animation for each layer-shell namespace (a glob). `quickshell-*` matches Lattice, the desktop shell with bar and launcher that the maintainer uses with shale.";
    animations = set animations { fast.open.duration_ms = 140; } "`animation()`: named animations.";
    monitors = set monitor {
      "DEL:U2720Q:ABC123" = {
        name = "desk";
        mode = "2560x1440@144";
        scale = 1.5;
      };
    } "`monitor()`: monitors by identity (`MAKE:MODEL:SERIAL`).";
    workspaces =
      list workspace
        [
          {
            name = "1";
            subspaces = [
              [ "desk" ]
              {
                each = "external";
                monitors = [ "desk" ];
              }
            ];
          }
        ]
        "`workspace()`: the workspaces and their monitors, in this order. Without any, there are ten workspaces that open on any monitor.";
    rules = list rule [
      {
        pattern = "firefox:*:*";
        workspace = "2";
      }
    ] "`rule()`: window and layer rules, in this order.";
    binds =
      set (orCommand bind)
        {
          "super+Return" = "ghostty";
        }
        "`bind()`: key bindings, a shell command or a Lua function for each key, mouse button, scroll direction or switch.";
    gestures = set (orCommand (fields (action // { inherit label; }))) {
      "swipe:3:left" = "shalec subspace -f next";
    } "`gesture()`: a shell command or a Lua function for each touchpad gesture.";
    hooks = list hook [
      {
        on = "session";
        lua = ''if new.locked and not old.locked then shale.spawn("playerctl pause") end'';
      }
    ] "`on()`: hooks, Lua functions that shale calls after a change.";
    commands = set types.lines {
      gap = ''shale.run("config", "outer_gap", args[1])'';
    } "`command()`: Lua functions for `shalec lua NAME`, with the arguments after the name in `args`.";
    layouts =
      set types.lines
        {
          rows = ''
            local boxes = {}
            for i in ipairs(windows) do
              boxes[i] = {x = 0, y = (i - 1) * area.height / #windows, width = area.width, height = area.height / #windows}
            end
            return boxes
          '';
        }
        "`layout()`: Lua functions that return the boxes of the tiled windows, for `layout.default` and `shalec subspace -l`.";
    autostart =
      list types.str
        [
          "latticectl start"
        ]
        "`autostart()`: commands that run once, at startup or when a reload adds them. `latticectl start` starts Lattice, the desktop shell that the maintainer uses.";
    idle = list idle [
      {
        timeout_ms = 300000;
        action = "dim";
      }
    ] "`idle()`: what happens after a time without input.";
    extraLua = mkOption {
      type = types.lines;
      default = "";
      example = ''require("rules").setup()'';
      description = "Lua code appended to `init.lua`.";
    };
    plugins = mkOption {
      type = types.attrsOf plugin;
      default = { };
      example = lib.literalExpression "{ smart_gaps.src = ./plugins/smart_gaps; }";
      description = "`plugin()`: Lua plugin folders, by name. They load in the order of their names. The other options take precedence over them: `rules` are written above the plugins in the file, everything else below.";
    };
    luaModules = mkOption {
      type = types.attrsOf (types.either types.path types.lines);
      default = { };
      example = lib.literalExpression "{ rules = ./rules.lua; }";
      description = "Lua files next to `init.lua`, for `require` in `extraLua`. Names are given without `.lua`.";
    };
  };
}
