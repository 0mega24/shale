# SPDX-License-Identifier: BSD-2-Clause
# Writes the options of options.nix as Lua, and has shale check it: a mistake fails the build.
{
  lib,
  pkgs,
  cfg,
  shale,
}:
let
  toLua = lib.generators.toLua { };
  # Drops what is not set, also in the tables below.
  clean = lib.filterAttrsRecursive (_: v: v != null && v != { });
  function = args: body: lib.mkLuaInline "function(${args})\n${lib.removeSuffix "\n" body}\nend";
  call = name: args: "${name}(${lib.concatMapStringsSep ", " toLua args})\n";
  # The command or the function of a bind or a gesture.
  action =
    option: name: b:
    if (b.command == null) == (b.lua == null) then
      throw "programs.shale.${option}.\"${name}\" needs a command or lua, and not both"
    else if b.lua != null then
      function "" b.lua
    else
      b.command;
  # The table after them, when it is not empty.
  bindOptions =
    b:
    let
      options = clean (
        removeAttrs b [
          "command"
          "lua"
        ]
      );
    in
    lib.optional (options != { }) options;
  subspace =
    s:
    if lib.isList s then
      s
    else
      lib.mkLuaInline "each(${lib.concatMapStringsSep ", " toLua ([ s.each ] ++ s.monitors)})";
  each = f: set: lib.concatStrings (lib.mapAttrsToList f set);

  flat =
    prefix: set:
    lib.concatMapAttrs (
      name: v: if lib.isAttrs v then flat "${prefix}${name}." v else { ${prefix + name} = v; }
    ) (clean set);
  prefixed = prefix: lib.mapAttrs' (name: lib.nameValuePair (prefix + name));
  config =
    flat "" cfg.settings
    // prefixed "mirror." cfg.mirrors
    // prefixed "scratchpad.command." cfg.scratchpads
    // prefixed "animation.layer." cfg.layerAnimations;

  init = lib.concatStrings [
    "-- Written by Nix (programs.shale).\n"
    (lib.optionalString cfg.extendFirstConfig (call "dofile" [ "${shale}/share/shale/init.lua" ]))
    # The config overrules a plugin: the first rule that matches wins, and the last value of the rest.
    (lib.concatMapStrings (
      r:
      call "rule" [
        r.pattern
        (clean (removeAttrs r [ "pattern" ]))
      ]
    ) cfg.rules)
    (each (
      name: p:
      call "plugin" [
        name
        p.options
      ]
    ) plugins)
    (lib.optionalString (config != { }) (call "config" [ config ]))
    (each (
      device: s:
      call "input" [
        device
        (clean s)
      ]
    ) cfg.inputs)
    (each (
      name: p:
      call "animation" [
        name
        (clean p)
      ]
    ) cfg.animations)
    (each (
      id: m:
      call "monitor" [
        id
        (clean m)
      ]
    ) cfg.monitors)
    (lib.concatMapStrings (w: call "workspace" ([ w.name ] ++ map subspace w.subspaces)) cfg.workspaces)
    # After the names of monitors.
    (each (
      scope: s:
      each (
        key: v:
        call "config_for" [
          scope
          key
          v
        ]
      ) (flat "" s)
    ) cfg.scopes)
    (each (
      keys: b:
      call "bind" (
        [
          keys
          (action "binds" keys b)
        ]
        ++ bindOptions b
      )
    ) cfg.binds)
    (each (
      name: g:
      call "gesture" (
        [
          name
          (action "gestures" name g)
        ]
        ++ bindOptions g
      )
    ) cfg.gestures)
    (lib.concatMapStrings (
      h:
      call "on" [
        h.on
        (function "new, old" h.lua)
      ]
    ) cfg.hooks)
    (each (
      name: lua:
      call "command" [
        name
        (function "args" lua)
      ]
    ) cfg.commands)
    (each (
      name: lua:
      call "layout" [
        name
        (function "area, windows" lua)
      ]
    ) cfg.layouts)
    (lib.optionalString (cfg.autostart != [ ]) (call "autostart" [ cfg.autostart ]))
    (lib.optionalString (cfg.idle != [ ]) (call "idle" [ (map clean cfg.idle) ]))
    (lib.optionalString (cfg.extraLua != "") "${lib.removeSuffix "\n" cfg.extraLua}\n")
  ];
  plugins = lib.filterAttrs (_: p: p.enable) cfg.plugins;
  files = {
    inherit init;
  }
  // cfg.luaModules;
in
pkgs.runCommand "shale-config" { } ''
  mkdir $out
  ${each (name: file: ''
    cp ${if lib.types.path.check file then file else pkgs.writeText "${name}.lua" file} $out/${name}.lua
  '') files}
  ${each (name: p: ''
    mkdir -p $out/plugins
    cp -r ${p.src} $out/plugins/${name}
  '') plugins}
  ${lib.getExe shale} --check-config $out
''
