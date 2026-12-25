# SPDX-License-Identifier: BSD-2-Clause
# A password login through greetd on a NixOS machine with only the shale module: the session must
# find its portal, keyring, PipeWire, Xwayland and systemd target. `nix flake check` runs it (KVM).
module:
{ pkgs, ... }:
let
  # As in a terminal of the session: with the environment of shale and nothing else.
  doctor = pkgs.writeShellScript "doctor-in-session" ''
    xargs -0 -a /proc/$(pgrep -x shale)/environ sh -c 'exec env -i "$@" shale-doctor' _
  '';
  # Not `systemctl --machine=alice@`: that is a second login, and it starts a locked keyring.
  systemctl = "su alice -c 'XDG_RUNTIME_DIR=/run/user/$(id -u alice) systemctl --user";
  # A session that ends shows the login again, and its target never comes.
  waitForSession = pkgs.writeShellScript "wait-for-session" ''
    until ${systemctl} is-active shale-session.target'; do
      if journalctl -b -t greetd -g 'session closed for user alice'; then
        echo "The session ended at its start."
        tail -n 50 ~alice/.local/state/shale/shale.log
        journalctl -b -n 30
        exit 1
      fi
      sleep 1
    done
  '';
in
{
  name = "shale";

  nodes.machine =
    { lib, ... }:
    {
      imports = [ module ];
      programs.shale = {
        enable = true;
        # The machine has no GPU.
        extraSessionCommands = "export WLR_RENDERER=pixman";
      };
      services.greetd = {
        enable = true;
        useTextGreeter = true;
        settings.default_session.command = "${lib.getExe pkgs.tuigreet} --cmd /run/current-system/sw/bin/shale-session";
      };
      users.users.alice = {
        isNormalUser = true;
        password = "foobar";
      };
      # The default -vga std has no DRM driver that wlroots can use.
      virtualisation.qemu.options = [ "-vga none -device virtio-gpu-pci" ];
      virtualisation.memorySize = 2048;
    };

  testScript =
    { nodes, ... }:
    ''
      machine.wait_for_unit("greetd.service")
      machine.succeed(
          "grep -q '^Exec=\"/nix/store/.*/bin/shale-session\"' "
          "${nodes.machine.services.displayManager.sessionData.desktops}/share/wayland-sessions/shale.desktop"
      )
      machine.wait_until_tty_matches("1", "Username")
      machine.send_chars("alice\n")
      machine.wait_until_tty_matches("1", "Password")
      machine.send_chars("foobar\n")

      machine.succeed("${waitForSession}")
      # The session's own variables, as the portal gets them from systemd.
      machine.succeed("${systemctl} show-environment' | grep -x XDG_CURRENT_DESKTOP=shale")
      report = machine.execute("su alice -c ${doctor} 2>&1")[1]
      print(report)
      for line in [
          "ok: session started by shale-session",
          "ok: one version in",
          "ok: Xwayland",
          "ok: audio and screen share (PipeWire)",
          "ok: shale-session.target",
          "ok: portal shares screens and windows",
          "ok: keyring is unlocked",
      ]:
          assert line in report, f"not in the report: {line}"
    '';
}
