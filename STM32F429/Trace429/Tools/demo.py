"""Generate a self-contained Chinese phone demo from the production C API.
No web server, browser extensions or Python dependencies are needed for playback.
"""
import csv
import io
import json
import os
from pathlib import Path
import subprocess

from test import ROOT, demo_server


def request(exe, path, status=200, mode=""):
    data = subprocess.check_output([exe, path, mode], timeout=8)
    meta, body = data.split(b"\r\n\r\n", 1)
    assert meta.startswith(f"HTTP/1.0 {status} ".encode()), (path, meta)
    assert b"Connection: close" in meta and b"Cache-Control: no-store" in meta
    if b"application/json" in meta:
        return json.loads(body)
    if b"text/csv" in meta:
        assert b"Content-Disposition: attachment" in meta
        return body.decode("utf-8")
    return body


def rows(text):
    records = list(csv.reader(io.StringIO(text)))
    assert all(len(r) == len(records[0]) for r in records), records[:3]
    return records[1:]


def exercise(exe):
    def get(path, *args, **kw):
        return request(exe, path, *args, **kw)

    assert get("/") == get("/index.html") == Path("Web/index.html").read_bytes()
    assert get("/favicon.ico", 204) == b""
    assert get("/api/orders", mode="empty") == []
    for path in ("/api/live", "/api/orders"):
        assert "error" in get(path, 503, "busy")
    invalid = get("/api/live", mode="invalid")
    assert invalid["temp"] == 215 and invalid["light"] is None and invalid["rh"] is None
    assert all(invalid["fix"][name] is None for name in ["latE7", "lonE7", "utc"])
    for path in ("order=-1", "order=1&order=3", "order=1&", "start=513", "order=4294967296", "order=1x"):
        assert "error" in get("/api/events?"+path, 400)
    for path in ("/unknown", "/api/events?order=99", "/api/wave?order=3&event=2"):
        assert "error" in get(path, 404)
    assert rows(get("/events.csv?order=3", mode="missing"))[0][-1] == "1"
    assert get("/api/events?order=3&start=12")["items"] == []
    result = {}
    def use(path):
        result[path] = get(path)
        return result[path]

    live = use("/api/live")
    assert live["order"]["id"] == 3 and live["order"]["missed"] == 3 and live["phase"] == 6
    assert live["perf"]["load"][0][-1] == 3
    diag = rows(use("/diagnostics.csv"))
    assert len(diag)==4 and all(len(r)==23 and r[0]=="simulation" and r[20]=="1" for r in diag)
    assert diag[1][7:11] == [""]*4
    assert all(r[-2:] == ["",""] for r in rows(get("/diagnostics.csv", mode="invalid")))
    orders = use("/api/orders")
    assert [h["order"]["id"] for h in orders] == [3, 2, 1]
    for h in orders:
        order = h["order"]
        n = order["id"]
        assert order["counts"] == [1]*5 and order["signed"] and order["replay"]
        assert order["last"]["utc"]-order["start"]["utc"] == order["elapsed"]//1000
        evt = use(f"/api/events?order={n}&start=0")["items"]
        track = use(f"/api/track?order={n}&start=0")["items"]
        assert len(evt) == 5 and set(e["kind"] for e in evt) == set(range(5))
        assert len(track) == h["points"] > 0
        assert all(p["fix"]["valid"] and p["fix"]["replay"] for p in track)
        assert all(e["duration"] > 0 and e["fix"]["replay"] for e in evt)
        events = rows(use(f"/events.csv?order={n}"))
        assert len(events) == len(evt)
        assert len(rows(use(f"/positions.csv?order={n}"))) == len(track)
        for e, row in zip(evt, events):
            assert int(row[1]) == e["id"] and int(row[5]) == e["peak"] and int(row[11]) == 1
            if n == 2:
                assert not e["fix"]["valid"] and row[12:14] == ["", ""]
                assert e["fix"]["latE7"] is None and e["fix"]["lonE7"] is None
        wave = use(f"/api/wave?order={n}&event=1")
        wave_csv = rows(use(f"/wave.csv?order={n}&event=1"))
        assert wave["samples"][100] == [480, -340, 2670]
        assert len(wave["samples"]) == len(wave_csv) == 301
        absent = []
        for i, (point, row) in enumerate(zip(wave["samples"], wave_csv)):
            assert int(row[2]) == (i-100)*10 and int(row[1]) == 1 and int(row[0]) == n
            if point is None:
                assert row[3:] == ["", "", "", "0"]
                absent.append(i)
            else:
                assert row[-1] == "1" and list(map(int, row[3:6])) == point
        assert absent == ([128, 129, 130] if n == 3 else [])
    print("PASS HTTP: 3 orders, 15 events, 903 acceleration slots, JSON/CSV equality, invalid GPS, errors")
    return result


def publish(data):
    dst = Path("Docs/模拟数据")
    dst.mkdir(parents=True, exist_ok=True)
    page = Path("Web/index.html").read_bytes().decode()
    code = json.dumps(data, ensure_ascii=False, separators=(",", ":")).replace("<", "\\u003c")
    marker = "<!-- OFFLINE_FIXTURE -->"
    assert page.count(marker) == 1
    page = page.replace(marker, "<script>window.TRACE_FIXTURE="+code+";</script>")
    (dst.parent/"离线演示.html").write_bytes(page.encode())
    for file, url in [("events", "/events.csv?order=3"), ("wave", "/wave.csv?order=3&event=1"),
                      ("positions", "/positions.csv?order=3"), ("diagnostics", "/diagnostics.csv")]:
        (dst/("demo_0003_"+file+".csv")).write_bytes(data[url].encode())
    print("Generated Docs/离线演示.html and 4 synthetic CSVs")


if __name__ == "__main__":
    os.chdir(ROOT)
    publish(exercise(demo_server()))
