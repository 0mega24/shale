#!/usr/bin/env python3
"""Preview or apply the Shale shortcut/autostart migration, with persistent backups."""
import argparse
import difflib
from datetime import datetime
from pathlib import Path
import shutil
import tempfile
import os
import re

ROOT = Path(__file__).resolve().parent.parent


def transform_rules(text):
    text = re.sub(r'rule\(\s*"quickshell"\s*,\s*\{blur\s*=\s*true\}\s*\)', 'rule("*quickshell*", {blur = true, blur_ignore_transparent = true})', text)
    if 'rule("*quickshell*", {blur = true, blur_ignore_transparent = true})' not in text:
        marker = "function M.setup()"
        if marker not in text:
            raise ValueError("Cannot find rules.lua setup function")
        text = text.replace(marker, marker + '\n    -- Blur only behind visible shell pixels.\n    rule("*quickshell*", {blur = true, blur_ignore_transparent = true})', 1)
    animation = 'config("animation.layer.quickshell*", "none")'
    if animation not in text:
        rule = 'rule("*quickshell*", {blur = true, blur_ignore_transparent = true})'
        text = text.replace(rule, rule + '\n    ' + animation, 1)
    return text


def transform(directory):
    files = {name: (directory / name).read_text() for name in ("keybinds.lua", "autostart.lua", "idle.lua", "rules.lua")}
    updated = dict(files)
    helper_bindings = "local SHELLCTL" in files["keybinds.lua"]
    bindings = {
        'bind("super+d", "rofi -show drun")': 'bind("super+d", "' + str(ROOT / "scripts/shellctl") + ' launcher")',
        'bind("super+shift+d", "rofi -show window")': 'bind("super+shift+d", "' + str(ROOT / "scripts/shellctl") + ' windows")',
        'bind("super+alt+d", "rofi -show run")': 'bind("super+alt+d", "' + str(ROOT / "scripts/shellctl") + ' run")',
        'bind("super+alt+l", "rofi -show window")': 'bind("super+alt+l", "' + str(ROOT / "scripts/shellctl") + ' windows")',
    }
    for old, new in bindings.items():
        if old not in updated["keybinds.lua"] and new not in updated["keybinds.lua"] and not helper_bindings:
            raise ValueError("Unrecognized keybinds.lua; missing " + old)
        updated["keybinds.lua"] = updated["keybinds.lua"].replace(old, new)
    marker = '\t-- Quickshell shell controls.\n'
    if marker not in updated["keybinds.lua"] and not helper_bindings:
        additions = marker + "".join('\tbind("' + key + '", "' + str(ROOT / "scripts/shellctl") + ' ' + action + '")\n' for key, action in [
            ("super+alt+x", "lock"), ("super+comma", "power"), ("super+ctrl+alt+n", "network"),
            ("super+alt+a", "audio"), ("super+alt+b", "bluetooth"), ("super+alt+v", "appearance")])
        updated["keybinds.lua"] = updated["keybinds.lua"].replace('\tbind("super+Return", "ghostty")', '\tbind("super+Return", "ghostty")\n\n' + additions)
        if marker not in updated["keybinds.lua"]:
            raise ValueError("Cannot locate insertion point for shell shortcuts")
    updated["autostart.lua"] = updated["autostart.lua"].replace('autostart("quickshell")', 'autostart("' + str(ROOT / "scripts/shellctl") + ' start")')
    updated["autostart.lua"] = updated["autostart.lua"].replace('\tautostart("swaybg -i $HOME/.config/assets/skyline.jpg -m fill")', '\t-- Wallpaper is managed by Quickshell.')
    # Shale continues to dim the screen; its suspend action must lock first.
    updated["idle.lua"] = updated["idle.lua"].replace('action = "systemctl suspend"', 'action = "' + str(ROOT / "scripts/shellctl") + ' suspend"')
    updated["keybinds.lua"] = re.sub(r"\t-- rofi-wayland.*?(?=\tbind\(\"super\+d\")", "\t-- Quickshell launchers; rofi remains for the calculator.\n", updated["keybinds.lua"], flags=re.S)
    updated["keybinds.lua"] = re.sub(r"\t-- Still dropped from sxhkdrc: the i3lock lock bind.*?\n\n", "", updated["keybinds.lua"], flags=re.S)
    updated["autostart.lua"] = re.sub(r"\t-- status bar: quickshell.*?(?=\tautostart)", "\t-- Quickshell reserves screen space with a native layer-shell panel.\n", updated["autostart.lua"], flags=re.S)
    updated["idle.lua"] = re.sub(r"-- No lock stage here on purpose:.*?(?=local M)", "-- Quickshell's suspend helper waits for a secure session lock before suspend.\n\n", updated["idle.lua"], flags=re.S)
    updated["rules.lua"] = transform_rules(updated["rules.lua"])
    return files, updated


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apply", action="store_true", help="write changes after backing up all originals")
    parser.add_argument("--rules-only", action="store_true", help="only fix blur/animation for shell surfaces")
    parser.add_argument("--directory", type=Path, default=ROOT.parent / "shale")
    args = parser.parse_args()
    if args.rules_only:
        originals = {"rules.lua": (args.directory / "rules.lua").read_text()}
        updated = {"rules.lua": transform_rules(originals["rules.lua"])}
    else:
        originals, updated = transform(args.directory)
    changed = [name for name in originals if originals[name] != updated[name]]
    if not changed:
        print("Shale integration is already applied.")
        return
    for name in changed:
        print("".join(difflib.unified_diff(originals[name].splitlines(True), updated[name].splitlines(True), fromfile=name, tofile=name + " (updated)")))
    if not args.apply:
        print("Preview only. Pass --apply to write these changes with backups.")
        return
    backup = ROOT / "integration" / "backups" / datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    backup.mkdir(parents=True)
    for name in changed:
        shutil.copy2(args.directory / name, backup / name)
    for name in changed:
        target = args.directory / name
        fd, temporary = tempfile.mkstemp(prefix=".quickshell-", dir=args.directory)
        try:
            with os.fdopen(fd, "w") as output:
                output.write(updated[name])
            shutil.copymode(target, temporary)
            os.replace(temporary, target)
        finally:
            if os.path.exists(temporary):
                os.unlink(temporary)
    print("Applied. Originals saved in", backup)
    if args.rules_only:
        print("Reload Shale (Super+Alt+R) to apply the shell surface rule.")
    else:
        print("Reload Shale (Super+Alt+R), stop the old swaybg process, and run scripts/shellctl start.")


if __name__ == "__main__":
    main()
