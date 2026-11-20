"""
VIKA /v1/control gia lap - de test firmware truoc khi server that deploy.

Lam dung nhu document/dieukhienthietbi.html:
  - kiem Bearer token (neu truyen --token / bien moi truong MOCK_TOKEN)
  - nhan hub_hello -> kiem tra schema/gioi han -> tra hub_ready (co server_time)
  - dem heartbeat, qua 45 s khong co ban tin thi dong ket noi
  - go lenh tay de gui command / catalogue_request, in va kiem tra ack/result

Chay:
  pip install "websockets>=13"
  python tools/control_mock/mock_vika_control.py --port 8766
Roi tren speaker dat VIKA_CONTROL_URI = "ws://<IP may PC>:8766/v1/control"
trong main/network/vika_credentials.h.

Lenh go tay (sau khi speaker da noi):
  list                      danh sach dich speaker khai bao
  on <id> | off <id>        traitOnOff
  bright <id> <0-100>       traitBrightness
  temp <id> <kelvin>        traitTempColor
  color <id> <r,g,b>        traitColor
  expired <id>              lenh da het han -> mong doi failed/expired
  dup                       gui lai lenh cuoi CUNG command_id -> mong doi ket qua cu
  dupx                      cung command_id nhung khac noi dung -> mong doi failed
  bad <id>                  sai child -> mong doi failed/device_denied
  sync                      catalogue_request (reason manual)
  quit
"""
import argparse
import asyncio
import copy
import json
import os
import sys
import time
import uuid
from datetime import datetime, timedelta, timezone
from http import HTTPStatus

from websockets.asyncio.server import serve

MAX_BYTES = 8192
MAX_TARGETS = 32
TRAITS = {"traitOnOff", "traitBrightness", "traitTempColor", "traitColor"}

state = {"ws": None, "hub": None, "devices": {}, "last_cmd": None,
         "connection_id": None, "last_rx": 0.0}


def now_iso(offset_s=0.0):
    return (datetime.now(timezone.utc) + timedelta(seconds=offset_s)).isoformat(timespec="milliseconds")


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


def check_devices(devices):
    problems = []
    if len(devices) > MAX_TARGETS:
        problems.append(f"{len(devices)} dich > {MAX_TARGETS}")
    ids = set()
    for d in devices:
        did = d.get("id")
        if not did:
            problems.append("thieu id")
            continue
        if did in ids:
            problems.append(f"id trung: {did}")
        ids.add(did)
        conn = d.get("connectivityType") or {"ble": "bluetooth"}.get(d.get("transport"), d.get("transport"))
        child = d.get("child")
        if conn == "bluetooth":
            ok = isinstance(child, str) and child.startswith("0x") and len(child) == 6
            if not ok:
                problems.append(f"{did}: BLE child phai la chuoi '0x%04X', dang la {child!r}")
        elif conn == "zigbee":
            if not (isinstance(child, int) and not isinstance(child, bool)):
                problems.append(f"{did}: Zigbee child phai la so nguyen, dang la {child!r}")
        for k in ("deviceID", "deviceEUI", "name", "kind", "capabilities"):
            if k not in d:
                problems.append(f"{did}: thieu {k}")
        names = [c.get("traitName") for c in d.get("capabilities", [])]
        if len(names) != len(set(names)) or len(names) > 8:
            problems.append(f"{did}: trait trung hoac > 8")
        for n in names:
            if n not in TRAITS:
                problems.append(f"{did}: trait la {n}")
    return problems


def remember_catalogue(msg, raw_len):
    devices = msg.get("devices", [])
    state["devices"] = {d["id"]: d for d in devices if "id" in d}
    log(f"   catalogue_version={msg.get('catalogue_version')} complete={msg.get('complete')} "
        f"{len(devices)} dich, {raw_len} byte")
    for d in devices:
        caps = ",".join(c.get("traitName", "?").replace("trait", "") for c in d.get("capabilities", []))
        log(f"     {d.get('id'):<28} {d.get('connectivityType', d.get('transport')):<9} "
            f"child={d.get('child')!r:<9} [{caps}] '{d.get('name')}' {d.get('room', '')}")
    if raw_len > MAX_BYTES:
        log(f"   !!! ban tin {raw_len} byte > {MAX_BYTES}")
    if msg.get("complete") is not True:
        log("   !!! thieu complete=true (server that se tu choi: incomplete_catalogue)")
    for p in check_devices(devices):
        log("   !!!", p)


def build_command(dev_id, trait, value, expires_in=5.0):
    d = state["devices"].get(dev_id)
    if d is None:
        log(f"Khong co dich '{dev_id}' - go 'list'")
        return None
    cid = str(uuid.uuid4())
    conn = d.get("connectivityType") or {"ble": "bluetooth"}.get(d.get("transport"), d.get("transport"))
    return {
        "v": 1, "type": "command", "command_id": cid,
        "connection_id": state["connection_id"], "boot_id": state["hub"]["boot_id"],
        "device_id": dev_id, "requestID": cid, "typeMessage": "control",
        "dataMessage": {
            "connectivityType": conn,
            "properties": {"command": "controlDevice", "data": {
                "deviceID": d.get("deviceID"), "deviceEUI": d.get("deviceEUI"), "child": d.get("child"),
                "traitName": trait, "value": value}}},
        "issued_at": now_iso(), "expires_at": now_iso(expires_in),
    }


async def send(msg):
    ws = state["ws"]
    if ws is None:
        log("Speaker chua noi")
        return
    txt = json.dumps(msg, ensure_ascii=False, separators=(",", ":"))
    log(f"-> {msg['type']} {txt[:300]}")
    await ws.send(txt)


async def console():
    loop = asyncio.get_running_loop()
    while True:
        line = (await loop.run_in_executor(None, sys.stdin.readline)).strip()
        if not line:
            continue
        p = line.split()
        cmd, args = p[0].lower(), p[1:]
        try:
            if cmd == "quit":
                os._exit(0)
            elif cmd == "list":
                for k, d in state["devices"].items():
                    print(f"  {k}  ({d.get('name')})")
            elif cmd in ("on", "off") and args:
                m = build_command(args[0], "traitOnOff", "On" if cmd == "on" else "Off")
            elif cmd == "bright" and len(args) == 2:
                m = build_command(args[0], "traitBrightness", args[1])
            elif cmd == "temp" and len(args) == 2:
                m = build_command(args[0], "traitTempColor", args[1])
            elif cmd == "color" and len(args) == 2:
                m = build_command(args[0], "traitColor", args[1])
            elif cmd == "expired" and args:
                m = build_command(args[0], "traitOnOff", "On", expires_in=-1)
            elif cmd == "bad" and args:
                m = build_command(args[0], "traitOnOff", "On")
                if m:
                    m["dataMessage"]["properties"]["data"]["child"] = 99
            elif cmd == "dup" and state["last_cmd"]:
                m = copy.deepcopy(state["last_cmd"])
            elif cmd == "dupx" and state["last_cmd"]:
                m = copy.deepcopy(state["last_cmd"])
                data = m["dataMessage"]["properties"]["data"]
                data["value"] = "Off" if data["value"] == "On" else "On"
            elif cmd == "sync":
                m = {"v": 1, "type": "catalogue_request", "connection_id": state["connection_id"],
                     "boot_id": state["hub"]["boot_id"], "request_id": str(uuid.uuid4()),
                     "reason": "manual", "expires_at": now_iso(5)}
            else:
                print("Lenh khong hop le - xem docstring dau file")
                continue
            if cmd in ("list",):
                continue
            if m:
                if m["type"] == "command" and cmd not in ("dup", "dupx"):
                    state["last_cmd"] = m
                await send(m)
        except Exception as e:  # loi go tay khong lam chet mock
            print("loi:", e)


def make_process_request(token):
    def process_request(connection, request):
        if request.path != "/v1/control":
            return connection.respond(HTTPStatus.NOT_FOUND, "chi co /v1/control\n")
        auth = request.headers.get("Authorization", "")
        if not auth.startswith("Bearer "):
            return connection.respond(HTTPStatus.UNAUTHORIZED, "thieu Bearer\n")
        if token and auth[7:] != token:
            return connection.respond(HTTPStatus.UNAUTHORIZED, "token sai\n")
        log(f"Handshake OK (token {len(auth) - 7} ky tu)")
        return None
    return process_request


async def handler(ws):
    if state["ws"] is not None:
        await ws.close(1008, "hub da co ket noi")
        return
    state["ws"], state["hub"] = ws, None
    state["last_rx"] = time.monotonic()
    log("Speaker da noi", ws.remote_address)

    async def watchdog():
        while True:
            await asyncio.sleep(5)
            if time.monotonic() - state["last_rx"] > 45:
                log("!!! 45 s khong co ban tin - dong ket noi (nhu server that)")
                await ws.close(1001, "heartbeat timeout")
                return
    wd = asyncio.create_task(watchdog())
    hello_deadline = time.monotonic() + 5
    try:
        async for raw in ws:
            state["last_rx"] = time.monotonic()
            raw_len = len(raw.encode() if isinstance(raw, str) else raw)
            try:
                msg = json.loads(raw)
            except ValueError:
                log("!!! ban tin khong phai JSON")
                continue
            t = msg.get("type")
            if t == "hub_hello":
                late = time.monotonic() > hello_deadline
                log(f"<- hub_hello hub_id={msg.get('hub_id')} boot_id={msg.get('boot_id')}"
                    + ("  !!! qua 5 s" if late else ""))
                state["hub"] = msg
                remember_catalogue(msg, raw_len)
                state["connection_id"] = str(uuid.uuid4())
                await send({"v": 1, "type": "hub_ready", "hub_id": msg.get("hub_id"),
                            "connection_id": state["connection_id"], "heartbeat_seconds": 15,
                            "command_timeout_seconds": 5, "server_time": now_iso(),
                            "catalogue_version": msg.get("catalogue_version"),
                            "catalogue_sync_interval_seconds": 600,
                            "catalogue_max_age_seconds": 1200,
                            "catalogue_sync_timeout_seconds": 5})
            elif t == "heartbeat":
                log("<- heartbeat")
            elif t == "catalogue":
                log(f"<- catalogue request_id={msg.get('request_id')}")
                remember_catalogue(msg, raw_len)
                await send({"v": 1, "type": "catalogue_ack", "accepted": True,
                            "catalogue_version": msg.get("catalogue_version"),
                            "request_id": msg.get("request_id")})
            elif t in ("command_ack", "command_result", "state_report", "catalogue_error"):
                log(f"<- {t} {json.dumps(msg, ensure_ascii=False)}")
                if msg.get("connection_id") != state["connection_id"]:
                    log("   !!! connection_id khong khop")
            else:
                log(f"<- {t} (mock khong biet) {raw[:200]}")
    finally:
        wd.cancel()
        state["ws"] = None
        log("Speaker ngat ket noi")


async def main():
    ap = argparse.ArgumentParser(description="Mock VIKA /v1/control")
    ap.add_argument("--host", default="0.0.0.0")
    ap.add_argument("--port", type=int, default=8766)
    ap.add_argument("--token", default=os.environ.get("MOCK_TOKEN", ""),
                    help="neu bo trong: nhan moi Bearer token")
    a = ap.parse_args()
    async with serve(handler, a.host, a.port, process_request=make_process_request(a.token),
                     max_size=MAX_BYTES * 2):
        log(f"Mock VIKA control: ws://{a.host}:{a.port}/v1/control")
        await console()


if __name__ == "__main__":
    asyncio.run(main())
