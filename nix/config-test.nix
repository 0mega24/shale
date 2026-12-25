# SPDX-License-Identifier: BSD-2-Clause
# Builds an example config with both modules: what they write, what they refuse, and shale's own check
# of the result. `nix flake check` runs it.
{ pkgs, self }:
let
  inherit (pkgs) lib;
  shale = self.packages.${pkgs.stdenv.hostPlatform.system}.default;
  schema = lib.importJSON ./config.json;

  home =
    config:
    (lib.evalModules {
      specialArgs = { inherit pkgs; };
      modules = [
        self.homeManagerModules.default
        {
          options.xdg.configFile = lib.mkOption { type = lib.types.attrsOf lib.types.anything; };
          config.programs.shale = {
            enable = true;
          }
          // config;
        }
      ];
    }).config;
  written = config: (home config).xdg.configFile."shale/init.lua".source;
  refused = config: !(builtins.tryEval (builtins.deepSeq (written config) true)).success;

  # Every setting at its default, so each option takes the value that shale has. An empty one that is no text
  # is null, "not set".
  parse =
    s:
    if s.default == "" && s.type != "string" then
      null
    else if
      lib.elem s.type [
        "int"
        "double"
        "bool"
        "cursor_size"
      ]
    then
      builtins.fromJSON s.default
    else
      s.default;
  defaults = lib.foldl' lib.recursiveUpdate { } (
    map (s: lib.setAttrByPath (lib.splitString "." s.key) (parse s)) schema.settings
  );

  example = {
    settings = {
      outer_gap = 8;
      blur.enabled = true;
      focused_border_color = "#112233,#445566cc,45deg";
      sticky_border_color = "";
      keyboard.layout = "us";
      layout.default = "first";
      monitor.primary = [
        "desk"
        "laptop"
      ];
    };
    scopes.desk.outer_gap = 12;
    inputs = {
      "Wacom HID 5256 Pen" = {
        monitor = "DP-1";
        map_keep_shape = true;
        map_size = "actual";
        map_position = "0,0";
      };
      "type:touchpad" = {
        tap_to_click = false;
        scroll_method = "edge";
      };
      "1d50:615e:ZMK Project Corne:0A1B2C3D".layout = "de";
    };
    mirrors.HDMI-A-1 = "primary";
    scratchpads.notes = ''sh -c "echo 'a\\b' ]]"'';
    layerAnimations."quickshell-*" = "none";
    animations.fast.open = {
      duration_ms = 140;
      tracks = [ "opacity" ];
      curve = "ease-out";
    };
    monitors."DEL:U2720Q:ABC123" = {
      name = "desk";
      scale = 1.5;
      vrr = "fullscreen";
      position = [
        0
        (-1440)
      ];
    };
    workspaces = [
      {
        name = "2";
        subspaces = [
          [ "desk" ]
          [
            "DP-2"
            "desk"
          ]
        ];
      }
      {
        name = "1";
        subspaces = [
          {
            each = "external";
            monitors = [ "desk" ];
          }
        ];
      }
    ];
    rules = [
      {
        pattern = "firefox:*:*";
        workspace = "2";
        go_to_window = false;
      }
      {
        pattern = "mpv";
        state = "floating";
        size = "640x50%";
        position = "-20,100%";
        blur_xray = "auto";
        private = "black";
      }
    ];
    binds = {
      XF86AudioPlay = {
        command = "playerctl play-pause";
        while_locked = true;
      };
      "super+Return" = "ghostty";
      "super+l" = {
        command = "latticectl lock";
        label = "Lock";
        repeats = false;
      };
      "super+scroll_up" = "shalec subspace -f prev";
      "super+w".lua = ''
        shale.run("node", "-f", "west")
      '';
    };
    gestures = {
      "pinch:2:in" = "shalec overview open";
      "swipe:3:left" = {
        label = "Next workspace";
        lua = ''
          shale.run("subspace", "-f", "next")
        '';
      };
    };
    hooks = [
      {
        on = "window";
        lua = "if not old then shale.spawn('true') end";
      }
    ];
    commands.gap = "shale.run('config', 'outer_gap', args[1])";
    layouts.first = "return #windows == 1 and { area } or nil";
    autostart = [ "latticectl start" ];
    idle = [
      {
        timeout_ms = 300000;
        action = "dim";
      }
      {
        timeout_ms = 600000;
        action = "off";
        power = "battery";
      }
    ];
    plugins = {
      quiet.src = ../contrib/plugins/quiet;
      restore = {
        src = ../contrib/plugins/restore;
        options = {
          programs.Code = "code --new-window";
          skip = [ "firefox" ];
        };
      };
      smart_gaps = {
        src = ../contrib/plugins/smart_gaps;
        options.gap = 12;
      };
      overruled.src = ./config-test-plugin;
      left_out = {
        enable = false;
        src = ./no-such-folder;
      };
    };
    luaModules.extra = "return { setup = function() bind('super+F12', 'true') end }";
    extraLua = "require('extra').setup()";
  };
  expected = pkgs.writeText "init.lua" (lib.readFile ./config-test.lua);

  refusals = {
    "an unknown setting" = refused { settings.no_such = 1; };
    "an unknown setting in a group" = refused { settings.blur.no_such = true; };
    "a wrong type" = refused { settings.outer_gap = "wide"; };
    "a number out of range" = refused { settings.input.accel_speed = 2; };
    "a size of a part that is none" = refused { inputs.pen.map_size = "big"; };
    "a setting that is not for one input device" = refused { inputs.pen.tablet_monitor = "DP-1"; };
    "a word that is no choice of a setting" = refused { settings.overview.style = "grid"; };
    "a color without #" = refused { settings.focused_border_color = "112233"; };
    "an angle without a color" = refused { settings.focused_border_color = "45deg"; };
    "two colors for a flag" = refused { settings.sticky_border_color = "#112233,#445566"; };
    "an unknown rule option" = refused {
      rules = [
        {
          pattern = "a";
          colour = "red";
        }
      ];
    };
    "a word that is no choice of a rule option" = refused {
      rules = [
        {
          pattern = "a";
          layer = "top";
        }
      ];
    };
    "a size of one number" = refused {
      rules = [
        {
          pattern = "a";
          size = "640";
        }
      ];
    };
    "a position from the right in %" = refused {
      rules = [
        {
          pattern = "a";
          position = "-5%,0";
        }
      ];
    };
    "a bind without a command" = refused { binds.F1.repeats = false; };
    "a gesture without a command" = refused { gestures."swipe:3:left" = { }; };
    "a bind with a command and Lua" = refused {
      binds.F1 = {
        command = "true";
        lua = "";
      };
    };
    "a rule without a pattern" = refused { rules = [ { workspace = "1"; } ]; };
    "a monitor position of one number" = refused { monitors.a.position = [ 1 ]; };
    "a monitor position too far away" = refused {
      monitors.a.position = [
        0
        1000001
      ];
    };
    "a scale that shale does not take" = refused { monitors.a.scale = 9; };
    "a workspace without a subspace" = refused {
      workspaces = [
        {
          name = "1";
          subspaces = [ ];
        }
      ];
    };
    "a subspace without a monitor" = refused {
      workspaces = [
        {
          name = "1";
          subspaces = [ [ ] ];
        }
      ];
    };
    "a refresh rate that shale does not know" = refused { monitors.a.vrr = "yes"; };
    "a fraction of a pixel in an animation" = refused { animations.a.open.offset_dx = 0.5; };
    "an unknown setting of a scope" = refused { scopes.desk.no_such = 1; };
    "a setting of a scope that is only for all of shale" = refused { scopes.desk.zoom.max = 2; };
  };
  failed = lib.attrNames (lib.filterAttrs (_: ok: !ok) refusals);

  nixos =
    config:
    (pkgs.nixos {
      imports = [ self.nixosModules.default ];
      programs.shale = {
        enable = true;
      }
      // config;
    }).config.environment.etc;
in
assert lib.assertMsg (failed == [ ]) "not refused: ${lib.concatStringsSep ", " failed}";
assert lib.assertMsg (!(nixos { } ? "xdg/shale")) "NixOS writes a config though nothing is set";
pkgs.runCommand "shale-config-test" { nativeBuildInputs = [ shale ]; } ''
  diff ${expected} ${written example}
  diff ${expected} ${(nixos example)."xdg/shale".source}/init.lua
  test -e ${(home example).xdg.configFile."shale/plugins/smart_gaps".source}/init.lua
  # The first config stands above all else, so what is set wins.
  test "$(sed -n 2,3p ${
    written {
      extendFirstConfig = true;
      binds."super+Return" = "ghostty";
    }
  })" = 'dofile("${shale}/share/shale/init.lua")
  bind("super+Return", "ghostty")'
  # shale has read every setting at its default, and the file has all that have one.
  test "$(grep -o '\["[a-z_.0-9]*"\] = ' ${written { settings = defaults; }} | wc -l)" = ${
    toString (lib.count (s: parse s != null) schema.settings)
  }
  # What Nix can not see, shale does: the build of a config with a mistake in its Lua fails.
  mkdir bad && echo 'config("no_such.key", 1)' > bad/init.lua
  ! shale --check-config bad
  touch $out
''
