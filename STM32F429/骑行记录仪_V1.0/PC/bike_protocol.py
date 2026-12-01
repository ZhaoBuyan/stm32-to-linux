"""BikeComputer PC protocol codec (mirrors Services/protocol.c).

Frame: A5 5A | ver=01 | cmd | seq | len(LE16) | payload | crc16(LE)
CRC-16/CCITT-FALSE over ver..payload inclusive.
"""
from __future__ import annotations

import struct
from dataclasses import dataclass

SOF = b"\xA5\x5A"
VERSION = 1
MAX_PAYLOAD = 64

CMD_GET_INFO = 0x01
CMD_GET_STATUS = 0x02
CMD_GET_CONFIG = 0x03
CMD_SET_CONFIG = 0x04
CMD_START_TRIP = 0x10
CMD_PAUSE_TRIP = 0x11
CMD_RESUME_TRIP = 0x12
CMD_STOP_TRIP = 0x13
CMD_LIST_TRIPS = 0x20
CMD_READ_TRIP_CHUNK = 0x21
CMD_GET_TRIP_SUMMARY = 0x22
CMD_EVENT_REPORT = 0x82

RESULT_TEXT = {
    0: "OK",
    1: "状态不允许",
    2: "参数错误",
    3: "无数据",
    4: "忙",
    5: "内部错误",
}

STATE_TEXT = ["自检", "就绪", "记录中", "已暂停", "完成", "故障"]
GPS_TEXT = ["无数据", "未定位", "已定位", "过期"]


def crc16(data: bytes) -> int:
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def encode(cmd: int, seq: int, payload: bytes = b"") -> bytes:
    if len(payload) > MAX_PAYLOAD:
        raise ValueError("payload too long")
    body = bytes([VERSION, cmd & 0xFF, seq & 0xFF, len(payload) & 0xFF,
                  (len(payload) >> 8) & 0xFF]) + payload
    crc = crc16(body)
    return SOF + body + struct.pack("<H", crc)


@dataclass
class Frame:
    cmd: int
    seq: int
    payload: bytes


class Parser:
    """Byte stream parser with resynchronisation, mirrors proto_feed()."""

    def __init__(self) -> None:
        self.buf = bytearray()
        self.frames: list[Frame] = []
        self.errors = {"crc": 0, "len": 0, "ver": 0}

    def feed(self, data: bytes) -> list[Frame]:
        self.buf.extend(data)
        out: list[Frame] = []
        while True:
            start = self.buf.find(SOF)
            if start < 0:
                self.buf = self.buf[-1:]
                break
            if start:
                del self.buf[:start]
            if len(self.buf) < 9:
                break
            ver, cmd, seq, lo, hi = self.buf[2:7]
            if ver != VERSION:
                self.errors["ver"] += 1
                del self.buf[:2]
                continue
            length = lo | (hi << 8)
            if length > MAX_PAYLOAD:
                self.errors["len"] += 1
                del self.buf[:2]
                continue
            total = 9 + length
            if len(self.buf) < total:
                break
            payload = bytes(self.buf[7:7 + length])
            crc_rx = self.buf[7 + length] | (self.buf[8 + length] << 8)
            crc_calc = crc16(bytes(self.buf[2:7 + length]))
            if crc_rx != crc_calc:
                self.errors["crc"] += 1
                del self.buf[:1]
                continue
            frame = Frame(cmd, seq, payload)
            out.append(frame)
            self.frames.append(frame)
            del self.buf[:total]
        return out


def parse_status(payload: bytes) -> dict:
    if len(payload) < 38:
        raise ValueError("status payload too short")
    f = struct.unpack_from("<BBHHHHIIIiihBBBHB", payload, 0)
    return {
        "state": f[0],
        "gps": f[1],
        "flags": f[2],
        "speed_kmh": f[3] / 100.0,
        "avg_kmh": f[4] / 100.0,
        "max_kmh": f[5] / 100.0,
        "distance_m": f[6],
        "active_s": f[7],
        "utc": f[8],
        "lat_e7": f[9],
        "lon_e7": f[10],
        "temp_c": f[11] / 10.0,
        "humidity": f[12],
        "light": f[13],
        "crash": f[14],
        "points": f[15],
        "page": f[16],
    }


def parse_trip(data: bytes) -> dict:
    slot, flags, start, dist, moving, points = struct.unpack_from("<BBIIHH", data, 0)
    return {
        "slot": slot,
        "flags": flags,
        "start_utc": start,
        "distance_m": dist,
        "moving_s": moving,
        "points": points,
    }


def parse_points(payload: bytes) -> list[dict]:
    if len(payload) < 5:
        return []
    idx, offset, got = payload[0], payload[1] | (payload[2] << 8), payload[3]
    pts = []
    for i in range(got):
        base = 4 + i * 15
        if base + 15 > len(payload):
            break
        t, lat, lon, speed, flags = struct.unpack_from("<IiiHB", payload, base)
        pts.append({"t": t, "lat": lat / 1e7, "lon": lon / 1e7,
                    "speed": speed / 100.0, "flags": flags, "index": offset + i})
    return pts


def selftest() -> int:
    """Round-trip and malformed-input checks; returns number of failures."""
    fails = 0

    def check(cond, name):
        nonlocal fails
        if not cond:
            fails += 1
            print("FAIL", name)

    frame = encode(CMD_GET_INFO, 7, b"\x11\x22\x33")
    check(len(frame) == 12, "length")
    check(frame[:2] == SOF, "sof")
    check(frame[2] == VERSION, "version")
    check(frame[3] == CMD_GET_INFO, "cmd")
    check(frame[4] == 7, "seq")
    check(frame[-2:] == struct.pack("<H", crc16(frame[2:-2])), "crc layout")

    p = Parser()
    check(len(p.feed(frame)) == 1, "single")
    check(p.frames[-1].payload == b"\x11\x22\x33", "payload")

    p = Parser()
    got = []
    for b in frame:
        got += p.feed(bytes([b]))
    check(len(got) == 1, "byte by byte")

    p = Parser()
    two = encode(CMD_START_TRIP, 1) + encode(CMD_STOP_TRIP, 2)
    check(len(p.feed(two)) == 2, "two frames")

    p = Parser()
    bad = bytearray(encode(CMD_GET_STATUS, 3))
    bad[-1] ^= 0xFF
    check(len(p.feed(bytes(bad) + encode(CMD_GET_STATUS, 4))) == 1, "bad crc recovery")
    check(p.errors["crc"] == 1, "bad crc counted")

    p = Parser()
    check(len(p.feed(bytes([0xA5, 0x5A, 0x01, 0x10, 0x01, 65, 0, 0, 0]))) == 0, "len>64")
    check(p.errors["len"] == 1, "len error")

    # status decode against a known layout
    payload = struct.pack("<BBHHHHIIIiihBBBHB", 2, 2, 0x000F, 2340, 1845, 3870, 12345,
                          3661, 1784116800, 312057600, 1213909450, 236, 54, 67, 1, 512, 0)
    st = parse_status(payload)
    check(st["speed_kmh"] == 23.4, "speed decode")
    check(st["distance_m"] == 12345, "distance decode")
    check(st["gps"] == 2, "gps decode")
    print("selftest failures:", fails)
    return fails


if __name__ == "__main__":
    raise SystemExit(1 if selftest() else 0)
