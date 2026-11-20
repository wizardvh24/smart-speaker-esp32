"""
Home gateway gia lap theo CHUAN document/speaker_communication.md - chay canh
Mosquitto tren PC de test speaker khi khong co gateway that.

  - Phat UDP broadcast 41234 moi 10 s nhu gateway that (gateway_communication.md 4.2)
  - validateEnvelope giong InterGatewayBridge (gateway_communication.md 4.5, buoc 3)
  - Moi yeu cau cua speaker den tren multipleGateway/speakerRequest (muc 2.1):
      G1  payload {command:"listDevice", requestID}
          -> multipleGateway/speaker/<MAC>/listDevice {requestID,status,encoding:"raw",data:[...]}
      G2  payload {requestID, typeMessage:"control", dataMessage}
          -> G3 multipleGateway/speaker/<MAC>/result {requestID,status,state_source | error}
          -> G4 multipleGateway/speaker/event {eventType:"updateTrait",deviceEUI,child,trait,value,timeStamp}
  - bridge/toZigbeeHandle, bridge/toBluetoothHandle: chi in ra (che do DIRECT_DRIVER)

Chay:
  1. Cai Mosquitto, tao user:  mosquitto_passwd -c pw.txt homegateway
     mosquitto.conf:  listener 1883 0.0.0.0 / allow_anonymous false / password_file pw.txt
  2. pip install "paho-mqtt>=2"
  3. python tools/control_mock/mock_gateway.py --password <mat khau>
     (them --compress de gui data dang Base64+zlib, --fail / --delay 4000 /
      --no-result de thu nhanh loi)
"""
import argparse
import base64
import json
import socket
import threading
import time
import zlib
from pathlib import Path

import paho.mqtt.client as mqtt

HERE = Path(__file__).resolve().parent


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


def local_ip():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("10.255.255.255", 1))
        return s.getsockname()[0]
    except OSError:
        return "127.0.0.1"
    finally:
        s.close()


def validate_envelope(env, my_mac):
    """Giong 7 buoc kiem tra cua InterGatewayBridge::validateEnvelope."""
    if not isinstance(env, dict):
        return "khong phai JSON object"
    for k in ("bridgeId", "sourceGateway", "targetGateway"):
        if not isinstance(env.get(k), str) or not env[k]:
            return f"thieu {k}"
    if len(env["bridgeId"]) > 160 or len(env["sourceGateway"]) > 64 or len(env["targetGateway"]) > 64:
        return "truong qua dai"
    if env.get("hopCount") != 0:
        return "hopCount phai = 0"
    if env["targetGateway"].upper() != my_mac:
        return f"targetGateway {env['targetGateway']} != {my_mac}"
    if env["sourceGateway"].upper() == my_mac:
        return "sourceGateway la chinh minh"
    if not isinstance(env.get("payload"), dict):
        return "thieu payload"
    return None


class Gateway:
    def __init__(self, a):
        self.a = a
        self.mac = a.mac.upper()
        self.ip = a.ip or local_ip()
        self.devices = json.loads(Path(a.devices).read_text(encoding="utf-8"))
        self.c = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=f"mock-gw-{self.mac}")
        self.c.username_pw_set(a.user, a.password)
        self.c.on_connect = self.on_connect
        self.c.on_message = self.on_message

    def on_connect(self, c, userdata, flags, rc, props=None):
        log(f"Noi broker {self.a.broker}:{self.a.port} rc={rc}")
        for t in ("multipleGateway/speakerRequest",
                  "bridge/toZigbeeHandle", "bridge/toBluetoothHandle"):
            c.subscribe(t, qos=1)

    def reply(self, speaker, kind, obj):
        topic = f"multipleGateway/speaker/{speaker}/{kind}"
        txt = json.dumps(obj, ensure_ascii=False)
        log(f"-> {topic} {txt[:200]}{'...' if len(txt) > 200 else ''} ({len(txt)} byte)")
        self.c.publish(topic, txt, qos=1)

    def on_message(self, c, userdata, msg):
        try:
            env = json.loads(msg.payload)
        except ValueError:
            log(f"<- {msg.topic}: khong phai JSON")
            return
        err = validate_envelope(env, self.mac)
        if err:
            log(f"<- {msg.topic} BI TU CHOI: {err}")
            return
        speaker, payload = env["sourceGateway"].upper(), env["payload"]
        log(f"<- {msg.topic} tu {speaker}: {json.dumps(payload, ensure_ascii=False)}")

        if msg.topic != "multipleGateway/speakerRequest":
            log("   (che do DIRECT_DRIVER - gateway that khong tra result cho topic nay)")
            return
        if payload.get("command") == "listDevice":
            self.send_list(speaker, payload.get("requestID", ""))
        elif "dataMessage" in payload:
            threading.Thread(target=self.execute, args=(speaker, payload), daemon=True).start()
        else:
            log("   !!! payload khong phai listDevice cung khong phai lenh dieu khien")

    def send_list(self, speaker, rid):
        frame = {"requestID": rid, "status": "success", "encoding": "raw", "data": self.devices}
        if self.a.compress:
            raw = json.dumps(self.devices, ensure_ascii=False).encode()
            frame["data"] = base64.b64encode(zlib.compress(raw, 9)).decode()
            frame["encoding"] = "zlib+base64"
        self.reply(speaker, "listDevice", frame)

    def execute(self, speaker, payload):
        rid = payload.get("requestID", "")
        time.sleep(self.a.delay / 1000)
        if self.a.no_result:
            log("   --no-result: khong tra result")
            return
        data = payload.get("dataMessage", {}).get("properties", {}).get("data", {})
        known = any(d.get("deviceEUI") == data.get("deviceEUI") for d in self.devices)
        if not known:   # that bai som (speaker_communication.md muc 2.3)
            self.reply(speaker, "result", {"requestID": rid, "status": "failed",
                                           "error": "DEVICE_NOT_FOUND"})
            return
        if self.a.fail:
            self.reply(speaker, "result", {"requestID": rid, "status": "failed",
                                           "error": "DRIVER_ERROR"})
            return
        self.reply(speaker, "result", {"requestID": rid, "status": "success",
                                       "state_source": "driver"})
        ev = {"eventType": "updateTrait", "deviceEUI": data.get("deviceEUI"),
              "child": data.get("child"), "trait": data.get("traitName"),
              "value": data.get("value"), "timeStamp": int(time.time() * 1000)}
        log("-> multipleGateway/speaker/event updateTrait")
        self.c.publish("multipleGateway/speaker/event", json.dumps(ev, ensure_ascii=False), qos=0)

    def broadcast_loop(self):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        pkt = json.dumps({"NAME": f"homeGateway_{self.mac}", "IP": self.ip,
                          "MAC": self.mac, "DEVICETYPE": "homeGateway"}).encode()
        while True:
            try:
                s.sendto(pkt, ("255.255.255.255", 41234))
            except OSError as e:
                log("UDP broadcast loi:", e)
            time.sleep(10)

    def run(self):
        log(f"Mock gateway MAC={self.mac} IP={self.ip}, {len(self.devices)} thiet bi")
        threading.Thread(target=self.broadcast_loop, daemon=True).start()
        self.c.connect(self.a.broker, self.a.port, keepalive=30)
        self.c.loop_forever()


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="Mock home gateway")
    ap.add_argument("--broker", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=1883)
    ap.add_argument("--user", default="homegateway")
    ap.add_argument("--password", required=True)
    ap.add_argument("--mac", default="A4B1C2D3E4F5")
    ap.add_argument("--ip", default="", help="IP phat trong UDP (mac dinh tu do)")
    ap.add_argument("--devices", default=str(HERE / "devices_sample.json"))
    ap.add_argument("--compress", action="store_true", help="(firmware hien KHONG nhan ban nen - chi de thu loi)")
    ap.add_argument("--fail", action="store_true")
    ap.add_argument("--no-result", action="store_true")
    ap.add_argument("--delay", type=int, default=150, help="ms truoc khi tra result")
    Gateway(ap.parse_args()).run()
