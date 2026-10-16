#!/usr/bin/env python3
"""Read network status and manage connections through NetworkManager.

Credentials travel over stdin and D-Bus only.
"""
import json
import sys
import time
import uuid

BUS = "org.freedesktop.NetworkManager"
BASE = "/org/freedesktop/NetworkManager"


def main():
    import dbus
    bus = dbus.SystemBus()

    def props(path, interface):
        return dbus.Interface(bus.get_object(BUS, path), "org.freedesktop.DBus.Properties").GetAll(interface)

    def wait_for_connection(path):
        deadline = time.monotonic() + 45
        while time.monotonic() < deadline:
            try:
                connection = props(path, BUS + ".Connection.Active")
            except dbus.DBusException as exc:
                raise ValueError("Connection ended. Check the password or edit the saved profile in Advanced.") from exc
            if connection["State"] == 2:
                return
            if connection["State"] == 4:
                raise ValueError("Connection failed. Check the password and network settings.")
            time.sleep(0.5)
        raise ValueError("Connection timed out. Check the network status or Advanced settings.")

    manager = dbus.Interface(bus.get_object(BUS, BASE), BUS)
    state = props(BASE, BUS)
    devices = [(path, props(path, BUS + ".Device")) for path in manager.GetDevices()]
    wifi_devices = [path for path, p in devices if p["DeviceType"] == 2]

    if sys.argv[1] == "status":
        connections = []
        for path in state["ActiveConnections"]:
            p = props(path, BUS + ".Connection.Active")
            if p["State"] == 2:
                connections.append({"name": str(p["Id"]), "type": str(p["Type"]), "path": str(path)})
        networks = []
        for device in wifi_devices:
            wireless = props(device, BUS + ".Device.Wireless")
            dev = dbus.Interface(bus.get_object(BUS, device), BUS + ".Device.Wireless")
            for path in dev.GetAllAccessPoints():
                p = props(path, BUS + ".AccessPoint")
                ssid = bytes(p["Ssid"]).decode("utf-8", "replace")
                if not ssid:
                    continue
                flags = int(p["RsnFlags"]) | int(p["WpaFlags"])
                security = "enterprise" if flags & 0x200 else "sae" if flags & 0x400 else "wpa-psk" if flags & 0x100 else "unsupported" if p["Flags"] & 1 else "open"
                networks.append({"ssid": ssid, "strength": int(p["Strength"]), "security": security,
                                 "active": path == wireless["ActiveAccessPoint"], "path": str(path), "device": str(device)})
        networks.sort(key=lambda n: (not n["active"], -n["strength"]))
        unique = {}
        for network in networks:
            unique.setdefault((network["ssid"], network["security"]), network)
        return {"available": True, "wifi": bool(state["WirelessEnabled"]), "hasWifi": bool(wifi_devices),
                "connections": connections, "networks": list(unique.values())}

    request = json.loads(sys.stdin.readline())
    action = request["action"]
    if action == "radio":
        dbus.Interface(bus.get_object(BUS, BASE), "org.freedesktop.DBus.Properties").Set(BUS, "WirelessEnabled", dbus.Boolean(request["enabled"]))
    elif action == "scan":
        for device in wifi_devices:
            dbus.Interface(bus.get_object(BUS, device), BUS + ".Device.Wireless").RequestScan(dbus.Dictionary({}, signature="sv"))
    elif action == "disconnect":
        manager.DeactivateConnection(dbus.ObjectPath(request["path"]))
    elif action == "connect":
        ap = request["network"]
        ssid = props(ap["path"], BUS + ".AccessPoint")["Ssid"]
        settings_api = dbus.Interface(bus.get_object(BUS, BASE + "/Settings"), BUS + ".Settings")
        for path in settings_api.ListConnections():
            connection = dbus.Interface(bus.get_object(BUS, path), BUS + ".Settings.Connection")
            saved = connection.GetSettings()
            if bytes(saved.get("802-11-wireless", {}).get("ssid", [])) == bytes(ssid):
                security = saved.get("802-11-wireless-security", {})
                if ap["security"] in ("wpa-psk", "sae") and security.get("key-mgmt") not in ("wpa-psk", "sae"):
                    continue
                if ap["security"] == "open" and security:
                    continue
                if request.get("password") and ap["security"] in ("wpa-psk", "sae"):
                    security["psk"] = request["password"]
                    security["psk-flags"] = dbus.UInt32(0)
                    saved["802-11-wireless-security"] = security
                    connection.Update(saved)
                active = manager.ActivateConnection(path, dbus.ObjectPath(ap["device"]), dbus.ObjectPath(ap["path"]), timeout=35)
                wait_for_connection(active)
                return {"error": ""}
        if ap["security"] in ("enterprise", "unsupported"):
            raise ValueError("Configure this network in Advanced connections first.")
        settings = {
            "connection": {"id": ap["ssid"], "uuid": str(uuid.uuid4()), "type": "802-11-wireless"},
            "802-11-wireless": {"ssid": dbus.ByteArray(ssid), "mode": "infrastructure"},
            "ipv4": {"method": "auto"}, "ipv6": {"method": "auto"}}
        if ap["security"] != "open":
            password = request.get("password", "")
            if not password:
                raise ValueError("Enter the Wi-Fi password for this new connection.")
            settings["802-11-wireless-security"] = {"key-mgmt": ap["security"], "psk": password}
        _, active = manager.AddAndActivateConnection(settings, dbus.ObjectPath(ap["device"]), dbus.ObjectPath(ap["path"]), timeout=35)
        wait_for_connection(active)
    else:
        raise ValueError("Unknown network action")
    return {"error": ""}


if __name__ == "__main__":
    try:
        print(json.dumps(main()))
    except Exception as exc:
        print(json.dumps({"available": False, "connections": [], "networks": [], "error": str(exc)}))
        sys.exit(1)
