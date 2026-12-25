# SPDX-License-Identifier: BSD-2-Clause
# A home-manager config that uses every option of programs.shale. site/nix/init.nix builds the init.lua that the module
# writes from it, and the site shows both.
{ config, ... }:
{
  programs.shale = {
    enable = true;
    extendFirstConfig = true; # keep the default key bindings
    settings = {
      outer_gap = 8;
      inner_gap = 8;
      focused_border_color = "#7DD3FC,#F0ABFC,45deg";
      corner.radius = 10;
      blur.enabled = true;
    };
    scopes.desk.outer_gap = 16;
    inputs."type:touchpad" = {
      natural_scroll = true;
      tap_to_click = true;
    };
    mirrors.HDMI-A-1 = "desk";
    scratchpads.notes = "foot -e nvim notes.md";
    layerAnimations."waybar" = "appear";
    animations.rise = {
      open = {
        duration_ms = 260;
        offset_dy = 60;
        curve = "cubic-bezier(0.2,1.3,0.4,1)";
      };
      close.duration_ms = 120;
    };
    monitors."DEL:U2720Q:ABC123" = {
      name = "desk";
      mode = "2560x1440@144";
      scale = 1.25;
    };
    workspaces = [
      {
        name = "web";
        subspaces = [ [ "desk" ] ];
      }
      {
        name = "code";
        subspaces = [
          [ "desk" ]
          {
            each = "external";
            monitors = [ "desk" ];
          }
        ];
      }
    ];
    rules = [
      {
        pattern = "mpv";
        state = "floating";
        size = "640x50%";
      }
    ];
    binds = {
      "super+Return" = "foot";
      "super+n" = "shalec scratchpad toggle notes";
      "super+g".lua = ''shale.run("config", "outer_gap", 0)'';
    };
    gestures."swipe:4:up" = "shalec overview open";
    hooks = [
      {
        on = "session";
        lua = ''if new.locked and not old.locked then shale.spawn("playerctl pause") end'';
      }
    ];
    commands.gap = ''shale.run("config", "outer_gap", args[1])'';
    layouts.rows = ''
      local boxes = {}
      for i in ipairs(windows) do
        boxes[i] = {x = 0, y = (i - 1) * area.height / #windows, width = area.width, height = area.height / #windows}
      end
      return boxes
    '';
    autostart = [ "waybar" ];
    idle = [
      {
        timeout_ms = 300000;
        action = "dim";
      }
      {
        timeout_ms = 600000;
        action = "swaylock -f";
      }
    ];
    plugins.smart_gaps.src = "${config.programs.shale.package}/share/shale/plugins/smart_gaps";
    luaModules.keys = ''bind("super+b", "firefox")'';
    extraLua = ''require("keys")'';
  };
}
