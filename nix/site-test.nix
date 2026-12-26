# SPDX-License-Identifier: BSD-2-Clause
# The site module on a NixOS machine: nginx starts and answers the start page, a docs page, the 404 page and a range of a
# clip from a small folder of media. `nix flake check` runs it next to the login test (KVM).
module:
{ pkgs, ... }:
let
  # One clip of 4 KiB: enough for a range request.
  media = pkgs.runCommand "shale-site-media" { } ''
    mkdir $out
    head -c 4096 /dev/zero > $out/tiles-web.mp4
  '';
in
{
  name = "shale-site";

  nodes.machine = {
    imports = [ module ];
    services.shale-site = {
      enable = true;
      inherit media;
    };
  };

  testScript = ''
    machine.wait_for_unit("nginx.service")
    machine.wait_for_open_port(8080)
    site = "http://localhost:8080"

    def get(path, *flags):
        return machine.succeed(f"curl -s {' '.join(flags)} -o /tmp/body -w '%{{http_code}}' {site}{path}")

    assert get("/") == "200"
    # Built for its own media: the start page loads its clip from this host.
    machine.succeed("grep -q 'src=\"/media/readme-work-1080p-still.jpg\"\\|poster=\"/media/readme-work-1080p-still.jpg\"' /tmp/body")
    assert get("/docs/settings/") == "200"
    machine.succeed("grep -q 'id=\"setting-outer_gap\"' /tmp/body")
    # No address set: no canonical link that names another host.
    machine.fail("grep -q 'rel=\"canonical\"' /tmp/body")
    # A folder without its slash goes to the same host and port.
    assert get("/demos") == "301"
    location = machine.succeed(f"curl -sI {site}/demos | grep -i '^location:'").strip()
    assert location.lower() == "location: /demos/", location
    assert get("/no/such/page/") == "404"
    machine.succeed("grep -q '<title>404' /tmp/body")
    assert get("/media/tiles-web.mp4", "-r 0-99") == "206"
    assert machine.succeed("stat -c %s /tmp/body").strip() == "100"
    headers = machine.succeed(f"curl -sI {site}/media/tiles-web.mp4")
    assert "max-age=604800" in headers, headers
  '';
}
