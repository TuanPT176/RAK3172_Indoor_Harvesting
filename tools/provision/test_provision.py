"""Offline checks for provision.py: python test_provision.py"""
import csv
import struct
import tempfile
from pathlib import Path

from chirpstack_api import api, common
from google.protobuf.empty_pb2 import Empty

import provision as p

KEY = "ab" * 16
ROW = {"name": "n1", "dev_eui": "aa" * 8, "dev_addr": "260b0001", "nwk_s_key": KEY, "app_s_key": KEY,
       "profile": "Harvest_v2", "rx1_delay": "5", "n_f_cnt_down": "1500"}


def frame(flag, body):
    return struct.pack(">BI", flag, len(body)) + body


def expect_exit(fn, *args):
    try:
        fn(*args)
    except SystemExit as e:
        return str(e)
    raise AssertionError("expected exit")


def fleet(*rows):
    path = Path(tempfile.mkdtemp()) / "fleet.csv"
    with open(path, "w", newline="") as f:
        writer = csv.DictWriter(f, p.COLUMNS)
        writer.writeheader()
        writer.writerows(rows)
    return path


class FakeServer:
    """Just enough of ChirpStack to count what a run writes."""

    def __init__(self, app_id=p.APP_ID):
        self.devices, self.sessions, self.profiles, self.writes, self.app_id = {}, {}, [], [], app_id

    def __call__(self, method, req, response_type):
        name = method.split("/")[1]
        if method.startswith("api.DeviceProfileService"):
            if name == "Create":
                self.writes.append("profile")
                self.profiles.append(req.device_profile)
                return api.CreateDeviceProfileResponse(id="pid")
            if name == "Get":
                return api.GetDeviceProfileResponse(device_profile=self.profiles[0])
            items = [api.DeviceProfileListItem(id="pid", name=x.name) for x in self.profiles]
            return api.ListDeviceProfilesResponse(result=items)
        if name == "Get":
            if req.dev_eui not in self.devices:
                raise p.RpcError("16", "")  # what a tenant key really gets
            return api.GetDeviceResponse(device=self.devices[req.dev_eui])
        if name == "GetActivation":
            found = self.sessions.get(req.dev_eui)
            return api.GetDeviceActivationResponse(device_activation=found)
        self.writes.append(name)
        if name == "Create":
            self.devices[req.device.dev_eui] = req.device
        elif name == "Update":
            self.devices[req.device.dev_eui] = req.device
        elif name == "Activate":
            self.sessions[req.device_activation.dev_eui] = req.device_activation
        return Empty()


def run(server, row, enable=False, go=True):
    original, p.call = p.call, server
    try:
        act = lambda _msg: go
        profile_id = p.ensure_profile(api, common, row["profile"], int(row["rx1_delay"]), act)
        p.provision(api, row, profile_id, enable, act)
    finally:
        p.call = original


# gRPC-web replies
msg = b"\x0a\x01x"
assert p.parse_grpc_web(frame(0, msg) + frame(0x80, b"grpc-status:0\r\n"), {}) == msg
assert p.parse_grpc_web(b"", {"grpc-status": "0"}) == b""
for raw, headers in [(frame(0x80, b"grpc-status:16\r\ngrpc-message:bad%20key\r\n"), {}), (b"<html>", {})]:
    try:
        p.parse_grpc_web(raw, headers)
        raise AssertionError("expected RpcError")
    except p.RpcError:
        pass

# fleet.csv validation, and keys stay out of error messages
assert p.load_fleet(fleet(ROW))[1] == {"Harvest_v2": 5}
error = expect_exit(p.load_fleet, fleet({**ROW, "nwk_s_key": "zz" + KEY[2:]}))
assert "nwk_s_key" in error and KEY[2:] not in error
expect_exit(p.load_fleet, fleet(ROW, {**ROW, "dev_eui": "bb" * 8}))  # duplicate name
second = {**ROW, "name": "n2", "dev_eui": "bb" * 8, "dev_addr": "260b0002"}
assert len(p.load_fleet(fleet(ROW, second))[0]) == 2
assert "mixes" in expect_exit(p.load_fleet, fleet(ROW, {**second, "rx1_delay": "1"}))
assert p.load_fleet(fleet(ROW, {**second, "rx1_delay": "1"}), ["n1"])[1] == {"Harvest_v2": 5}  # pilot one node
assert "not in fleet" in expect_exit(p.load_fleet, fleet(ROW), ["n9"])

# Profile keeps the node's timing, or ChirpStack would send RxTimingSetupReq
profile = p.build_profile(api, common, "Harvest_v2", 5)
assert (profile.rx1_delay, profile.abp_rx1_delay, profile.abp_rx2_dr) == (5, 5, 2)
assert "decodeUplink" in profile.payload_codec_script

# A dry run writes nothing
server = FakeServer()
run(server, ROW, go=False)
assert server.writes == []

# New devices start disabled with one network key in all three fields
run(server, ROW)
assert server.writes == ["profile", "Create", "Activate"]
assert server.devices[ROW["dev_eui"]].is_disabled
session = server.sessions[ROW["dev_eui"]]
assert session.nwk_s_enc_key == session.s_nwk_s_int_key == session.f_nwk_s_int_key == KEY
assert session.n_f_cnt_down == 1500

# A re-run never resets a live session
server.writes.clear()
run(server, ROW)
assert server.writes == []

# Enabling touches only the disabled flag
run(server, ROW, enable=True)
assert server.writes == ["Update"] and not server.devices[ROW["dev_eui"]].is_disabled

# Another group's device is left alone
server = FakeServer()
server.devices[ROW["dev_eui"]] = api.Device(dev_eui=ROW["dev_eui"], application_id="other")
assert "another application" in expect_exit(run, server, ROW)
assert server.writes == ["profile"]

# TTN export: counter margin, RX1 delay from the MAC state, v2 override, unseen nodes skipped
ns = {"session": {"dev_addr": "260B646D", "last_f_cnt_up": 9, "last_n_f_cnt_down": 40,
                  "keys": {"f_nwk_s_int_key": {"key": KEY.upper()}}},
      "mac_state": {"current_parameters": {"rx1_delay": 5}}}
as_reply = {"session": {"last_a_f_cnt_down": 70, "keys": {"app_s_key": {"key": KEY}}}}
paths = []
original, p.ttn_get = p.ttn_get, lambda path: paths.append(path) or (ns if "/ns/" in path else as_reply)
row = p.ttn_row("raingaugetest", {"ids": {"device_id": "rak3172-harves-1", "dev_eui": "AA" * 8}})
assert row["n_f_cnt_down"] == 70 + p.FCNT_MARGIN and row["rx1_delay"] == 5
assert "field_mask=session," not in paths[0]  # the whole session needs the traffic right
assert row["profile"] == "Harvest_v2" and row["dev_addr"] == "260b646d" and row["nwk_s_key"] == KEY
row = p.ttn_row("raingaugetest20", {"ids": {"device_id": "rg-dev-01", "dev_eui": "BB" * 8}})
assert row["profile"] == "RG_Dev"
ns = {"session": {"dev_addr": "260B646D"}}
assert p.ttn_row("raingaugetest20", {"ids": {"device_id": "rg-dev-07", "dev_eui": "CC" * 8}}) is None
ns = {"session": {"dev_addr": "260B646D", "last_f_cnt_up": 9, "keys": {"f_nwk_s_int_key": {}}}}
assert "view device keys" in expect_exit(
    p.ttn_row, "raingaugetest20", {"ids": {"device_id": "rg-dev-02", "dev_eui": "DD" * 8}})
p.ttn_get = original

# Enabling the whole fleet by mistake is refused
class Args:
    only, enable, go = None, True, True
assert "--only" in expect_exit(p.apply, Args)

print("ok")
