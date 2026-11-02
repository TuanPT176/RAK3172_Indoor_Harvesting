#!/usr/bin/env python3
"""Move ABP nodes from TTN to ChirpStack in bulk. fleet.csv is the single source of truth.

  pip install chirpstack-api
  TTN_API_KEY         TTN key with the "view device keys" right on both apps
  CHIRPSTACK_API_KEY  ChirpStack tenant API key

  python provision.py export-ttn                                  TTN -> fleet.csv (gitignored, holds keys)
  python provision.py apply                                       dry run, writes nothing
  python provision.py apply --go                                  create profiles and disabled devices
  python provision.py apply --go --enable --only rak3172-harves-1 cut over named nodes

Gateways forward to both servers, so an enabled device on ChirpStack that still exists on TTN gets
downlinks from both. Devices stay disabled until that node is removed from TTN.
"""
import argparse
import csv
import json
import os
import re
import struct
import sys
import urllib.parse
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
FLEET = HERE / "fleet.csv"
TTN = "https://eu1.cloud.thethings.network"
CHIRPSTACK = "https://chirpstack.ttlab.manhthao.uk"
TENANT_ID = "453b49ae-58c2-443b-92c6-82496b03a591"
APP_ID = "8e45b485-8455-4055-90d9-e560a1caeeed"  # Indoor_Sensor_Harvesting

TTN_APPS = {"raingaugetest": "Harvest_v1", "raingaugetest20": "RG_Dev"}
V2_NODES = {"rak3172-harves-1", "rak3172-harves-2"}  # update when a node moves to payload v2
PROFILES = {
    "Harvest_v2": "ttn_decoder_v2.js",
    "Harvest_v1": "harvest_v1_decoder.js",
    "RG_Dev": "rg_dev_decoder.js",
}
COLUMNS = ["name", "dev_eui", "dev_addr", "nwk_s_key", "app_s_key", "profile", "rx1_delay", "n_f_cnt_down"]
HEX_LEN = {"dev_eui": 16, "dev_addr": 8, "nwk_s_key": 32, "app_s_key": 32}
FCNT_MARGIN = 1000  # TTN keeps sending between export and cut-over; the node drops any lower counter
# Plain "session" also selects the downlink queue, which needs the traffic right
NS_FIELDS = ("mac_state.current_parameters.rx1_delay,session.dev_addr,session.keys.f_nwk_s_int_key.key,"
             "session.last_f_cnt_up,session.last_n_f_cnt_down")


def die(msg):
    sys.exit("error: " + msg)


def env(name):
    return os.environ.get(name) or die(name + " is not set")


class RpcError(Exception):
    def __init__(self, code, message):
        super().__init__(f"grpc-status {code}: {message}")
        self.code = code


def parse_grpc_web(raw, headers):
    """Return the message bytes of a gRPC-web reply, raising RpcError unless grpc-status is 0."""
    data, status, i = b"", dict(headers), 0
    while i + 5 <= len(raw):
        flag, size = struct.unpack(">BI", raw[i:i + 5])
        body = raw[i + 5:i + 5 + size]
        i += 5 + size
        if flag & 0x80:
            for line in body.decode().split("\r\n"):
                key, _, value = line.partition(":")
                status[key.strip().lower()] = value.strip()
        else:
            data = body
    if status.get("grpc-status") != "0":
        raise RpcError(status.get("grpc-status"), urllib.parse.unquote(status.get("grpc-message", "no grpc-status")))
    return data


def call(method, request, response_type):
    # Native gRPC is untested through the proxy and REST is not exposed; gRPC-web is what the web UI uses.
    payload = request.SerializeToString()
    req = urllib.request.Request(
        f"{CHIRPSTACK}/{method}",
        b"\0" + struct.pack(">I", len(payload)) + payload,
        {
            "content-type": "application/grpc-web+proto",
            "x-grpc-web": "1",
            "authorization": "Bearer " + env("CHIRPSTACK_API_KEY"),
            "user-agent": "ttlab-provision",
        },
    )
    with urllib.request.urlopen(req, timeout=30) as r:
        headers = {k.lower(): v for k, v in r.headers.items()}
        return response_type.FromString(parse_grpc_web(r.read(), headers))


def ttn_get(path):
    req = urllib.request.Request(
        TTN + path, headers={"authorization": "Bearer " + env("TTN_API_KEY"), "user-agent": "ttlab-provision"})
    with urllib.request.urlopen(req, timeout=30) as r:
        return json.load(r)


def ttn_row(app, dev):
    """One fleet.csv row for a TTN device, or None if it never uplinked (no node to move)."""
    dev_id = dev["ids"]["device_id"]
    ns = ttn_get(f"/api/v3/ns/applications/{app}/devices/{dev_id}?field_mask={NS_FIELDS}")
    if not ns.get("session", {}).get("last_f_cnt_up"):
        print(f"skip {dev_id}: no uplink yet", file=sys.stderr)
        return None
    session = ns["session"]
    app_session = ttn_get(f"/api/v3/as/applications/{app}/devices/{dev_id}?field_mask=session")["session"]
    try:
        nwk_s_key = session["keys"]["f_nwk_s_int_key"]["key"]
        app_s_key = app_session["keys"]["app_s_key"]["key"]
    except KeyError:
        die(f"{dev_id}: TTN returned no plain keys, the API key needs the view device keys right")
    # 1.0.x shares one downlink counter, TTN splits it between NS and AS
    last_down = max(session.get("last_n_f_cnt_down", 0), app_session.get("last_a_f_cnt_down", 0))
    return {
        "name": dev_id,
        "dev_eui": dev["ids"]["dev_eui"].lower(),
        "dev_addr": session["dev_addr"].lower(),
        "nwk_s_key": nwk_s_key.lower(),
        "app_s_key": app_s_key.lower(),
        "profile": "Harvest_v2" if dev_id in V2_NODES else TTN_APPS[app],
        "rx1_delay": ns.get("mac_state", {}).get("current_parameters", {}).get("rx1_delay", 1),
        "n_f_cnt_down": last_down + FCNT_MARGIN,
    }


def export_ttn(_args):
    rows = []
    for app in TTN_APPS:
        for dev in ttn_get(f"/api/v3/applications/{app}/devices?field_mask=name&limit=100")["end_devices"]:
            row = ttn_row(app, dev)
            if row:
                rows.append(row)
    # "x" so a re-export cannot wipe hand edits
    with open(FLEET, "x", newline="") as f:
        writer = csv.DictWriter(f, COLUMNS)
        writer.writeheader()
        writer.writerows(rows)
    print(f"wrote {len(rows)} devices to {FLEET}")


def load_fleet(path, only=None):
    """Validate fleet.csv. Errors name the field, never its value, because the values are keys."""
    with open(path, newline="") as f:
        rows = list(csv.DictReader(f))
    for r in rows:
        for field, size in HEX_LEN.items():
            if not re.fullmatch(f"[0-9a-fA-F]{{{size}}}", r[field] or ""):
                die(f"{r['name']}: {field} must be {size} hex characters")
            r[field] = r[field].lower()
        if r["profile"] not in PROFILES:
            die(f"{r['name']}: unknown profile {r['profile']}")
        if not (r["rx1_delay"].isdigit() and 1 <= int(r["rx1_delay"]) <= 15):
            die(f"{r['name']}: rx1_delay must be 1-15")
        if not r["n_f_cnt_down"].isdigit():
            die(f"{r['name']}: n_f_cnt_down must be a number")
    for field in ("name", "dev_eui", "dev_addr"):
        values = [r[field] for r in rows]
        if len(set(values)) != len(values):
            die(f"duplicate {field} in fleet.csv")
    if only:
        unknown = set(only) - {r["name"] for r in rows}
        if unknown:
            die(f"not in fleet.csv: {sorted(unknown)}")
        rows = [r for r in rows if r["name"] in only]
    delays = {}
    for r in rows:
        # abp_rx1_delay belongs to the profile, so one wrong row would mis-time a whole group
        if delays.setdefault(r["profile"], r["rx1_delay"]) != r["rx1_delay"]:
            die(f"profile {r['profile']} mixes RX1 delays, move {r['name']} to its own profile")
    return rows, {k: int(v) for k, v in delays.items()}


def build_profile(api, common, name, rx1_delay):
    return api.DeviceProfile(
        tenant_id=TENANT_ID,
        name=name,
        region=common.AS923_2,
        region_config_id="as923_2",
        mac_version=common.LORAWAN_1_0_4,
        reg_params_revision=common.RP002_1_0_3,
        adr_algorithm_id="default",
        supports_otaa=False,
        flush_queue_on_activate=True,
        uplink_interval=3600,
        device_status_req_interval=0,  # every extra downlink costs the node energy
        # Without rx1_delay ChirpStack sends RxTimingSetupReq to pull the node back to the system 1 s
        rx1_delay=rx1_delay,
        abp_rx1_delay=rx1_delay,
        # What the node uses now. The server's RX2 DR is 0, so it will ask the node to move there
        abp_rx2_dr=2,
        abp_rx2_freq=921400000,
        payload_codec_runtime=api.JS,
        payload_codec_script=(HERE.parent / "decoder" / PROFILES[name]).read_text(encoding="utf-8"),
        auto_detect_measurements=True,
    )


def ensure_profile(api, common, name, rx1_delay, act):
    found = call("api.DeviceProfileService/List",
                 api.ListDeviceProfilesRequest(tenant_id=TENANT_ID, limit=100, search=name),
                 api.ListDeviceProfilesResponse).result
    match = [p.id for p in found if p.name == name]
    if match:
        existing = call("api.DeviceProfileService/Get", api.GetDeviceProfileRequest(id=match[0]),
                        api.GetDeviceProfileResponse).device_profile
        if existing.abp_rx1_delay != rx1_delay:
            die(f"profile {name} has abp_rx1_delay {existing.abp_rx1_delay}, fleet.csv says {rx1_delay}")
        return match[0]
    if act(f"create profile {name} (RX1 {rx1_delay} s)"):
        return call("api.DeviceProfileService/Create",
                    api.CreateDeviceProfileRequest(device_profile=build_profile(api, common, name, rx1_delay)),
                    api.CreateDeviceProfileResponse).id
    return None


def get_device(api, dev_eui):
    try:
        return call("api.DeviceService/Get", api.GetDeviceRequest(dev_eui=dev_eui), api.GetDeviceResponse).device
    except RpcError as e:
        # A tenant key gets UNAUTHENTICATED for an unknown device; a bad key already failed at profile List
        if e.code in ("5", "16"):
            return None
        raise


def provision(api, row, profile_id, enable, act):
    from google.protobuf.empty_pb2 import Empty

    dev_eui, name = row["dev_eui"], row["name"]
    device = get_device(api, dev_eui)
    if device is not None and device.application_id != APP_ID:
        die(f"{name}: {dev_eui} already belongs to another application, not touching it")
    if device is None:
        if act(f"create {name} ({'enabled' if enable else 'disabled'})"):
            call("api.DeviceService/Create", api.CreateDeviceRequest(device=api.Device(
                dev_eui=dev_eui, name=name, application_id=APP_ID, device_profile_id=profile_id,
                is_disabled=not enable)), Empty)
    elif enable and device.is_disabled and act(f"enable {name}"):
        device.is_disabled = False
        call("api.DeviceService/Update", api.UpdateDeviceRequest(device=device), Empty)

    # Never re-activate: it would reset the session counters of a live node
    active = device is not None and call(
        "api.DeviceService/GetActivation", api.GetDeviceActivationRequest(dev_eui=dev_eui),
        api.GetDeviceActivationResponse).HasField("device_activation")
    if not active and act(f"activate {name} ({row['dev_addr']}, NFCntDown {row['n_f_cnt_down']})"):
        nwk = row["nwk_s_key"]  # 1.0.x has one network key for all three fields
        call("api.DeviceService/Activate", api.ActivateDeviceRequest(device_activation=api.DeviceActivation(
            dev_eui=dev_eui, dev_addr=row["dev_addr"], app_s_key=row["app_s_key"], nwk_s_enc_key=nwk,
            s_nwk_s_int_key=nwk, f_nwk_s_int_key=nwk, n_f_cnt_down=int(row["n_f_cnt_down"]))), Empty)


def apply(args):
    from chirpstack_api import api, common

    only = args.only.split(",") if args.only else None
    if args.enable and not only:
        die("--enable needs --only, enable each node only after removing it from TTN")
    rows, delays = load_fleet(FLEET, only)

    def act(msg):
        print(("" if args.go else "[dry run] ") + msg)
        return args.go

    profile_ids = {name: ensure_profile(api, common, name, delays[name], act) for name in {r["profile"] for r in rows}}
    for row in rows:
        provision(api, row, profile_ids[row["profile"]], args.enable, act)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(required=True)
    sub.add_parser("export-ttn").set_defaults(run=export_ttn)
    p = sub.add_parser("apply")
    p.add_argument("--go", action="store_true", help="write to ChirpStack (default: dry run)")
    p.add_argument("--enable", action="store_true", help="enable the --only nodes")
    p.add_argument("--only", help="comma-separated device names")
    p.set_defaults(run=apply)
    args = parser.parse_args()
    args.run(args)


if __name__ == "__main__":
    main()
