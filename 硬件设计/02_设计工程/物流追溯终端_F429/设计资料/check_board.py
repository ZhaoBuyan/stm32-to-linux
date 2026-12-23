"""Offline regression test for Trace429B. Python 3.9+, no site packages."""
import csv
import json
import sys
import zipfile
from collections import defaultdict
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
# Review this contract before changing pins, including peripheral-side order.
PORTS = [
    "IMU_SCL IMU_SDA IMU_INT", "DHT_DATA", "LUX_RAW", "ENC_A ENC_B ENC_SW",
    "RF_SCK RF_MOSI RF_MISO RF_CS RF_RST", "GPS_TX GPS_RX", "WIFI_TX WIFI_RX",
    "DISP_SCL DISP_SDA", "LED_R LED_G LED_B", "BUZ_EN",
]
POWER = {
    "U1": "VBUS_5V GND BUCK_SW VBUS_5V BUCK_FB",
    "L1": "BUCK_SW 3V3", "R5": "3V3 BUCK_FB", "R6": "BUCK_FB GND",
    "R1": "3V3 RF_CS", "R2": "3V3 DHT_DATA", "R3": "LUX_RAW LUX_ADC",
    "R4": "BUZ_EN GND", "TP1": "VBUS_5V", "TP2": "GND", "TP3": "3V3",
}


def expected():
    pins = {}
    def add(ref, names):
        for index, name in enumerate(names.split(), 1):
            pins[f"{ref}.{index}"] = name
    for index, port in enumerate(PORTS, 1):
        add(f"J{index}", "3V3 GND " + port)
    for i in range(1, 16):
        add(f"C{i}", {11: "VBUS_5V", 14: "LUX_ADC"}.get(i, "3V3") + " GND")
    for ref, signals in POWER.items():
        add(ref, signals)
    with (HERE / "BTB引脚分配_RevB.csv").open(encoding="utf-8-sig", newline="") as src:
        rows = csv.reader(src)
        next(rows)
        for ref, number, original, net, *rest in rows:
            key = f"{ref}.{number}"
            if key in pins or ref not in ("CN1", "CN2") or not 1 <= int(number) <= 80:
                raise ValueError(key)
            pins[key] = "" if net == "NC" else net
    for ref, ground in [("CN1", (9, 39, 40, 79)), ("CN2", (3, 4, 11, 12, 17, 23, 24, 50, 71, 72, 73))]:
        for pin in range(1, 81):
            net = pins[f"{ref}.{pin}"]
            if (net == "GND") != (pin in ground) or (net == "VBUS_5V") != (ref == "CN2" and pin >= 75):
                raise ValueError(f"{ref}.{pin} power assignment incorrect")
    if pins["CN2.74"] or len(pins) != 255:
        raise ValueError("VBAT must be NC, 255 numbered pins required")
    return pins


def parse(text):
    entries = {}
    active = False
    for line in text.splitlines():
        if not line.strip():
            continue
        left, right = line.split("||", 1)
        head = json.loads(left)
        val = json.loads(right.removesuffix("|") or "null")
        kind = head["type"]
        if kind == "DOCHEAD":
            active = val["docType"] == "PCB"
        if not active or kind not in ("ATTR", "PAD_NET"):
            continue
        key = kind, head["id"]
        if head["ticket"] >= entries.get(key, (-1,))[0]:
            entries[key] = head["ticket"], val
    refs = {v["parentId"]: v["value"] for (k, _), (_, v) in entries.items()
            if v and k == "ATTR" and v.get("key") == "Designator"}
    result = {}
    for (kind, item), (_, val) in entries.items():
        if kind != "PAD_NET" or not val:
            continue
        _, part, pin, pad = json.loads(item)
        if not pin and not val["padNet"]:
            continue
        name = f"{refs[part]}.{pin}"
        if name in result:
            raise ValueError("duplicate pin " + name)
        result[name] = val["padNet"]
    return result


def check(name, source, exp):
    actual = parse(source)
    keys = sorted(key for key in exp.keys() | actual.keys() if exp.get(key) != actual.get(key))
    if keys:
        for key in keys[:30]:
            print(f"{name}: {key} expected {exp.get(key)!r}, found {actual.get(key)!r}", file=sys.stderr)
        raise ValueError(f"{name}: {len(keys)} mismatches")
    print(f"{name}: {len(actual)} numbered pins OK, CN2.75-80 = VBUS_5V, VBAT NC")


if __name__ == "__main__":
    desired = expected()
    check("folder", (ROOT/"Trace429B/pcb/Trace429B.epcb2").read_text("utf-8-sig"), desired)
    with zipfile.ZipFile(ROOT / "Trace429B.epro2") as archive:
        check("epro2", archive.read("Trace429B.epru").decode("utf-8-sig"), desired)
