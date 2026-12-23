"""Build and run the exact firmware domain/storage sources on the host."""
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "Build/Host"


def build(name, sources, extra=()):
    cc = shutil.which(os.environ.get("HOST_CC", "gcc"))
    if not cc:
        raise SystemExit("Set HOST_CC to a C11 compiler such as gcc.")
    env = os.environ.copy()
    env["PATH"] = str(Path(cc).parent) + os.pathsep + env.get("PATH", "")
    BUILD.mkdir(exist_ok=True, parents=True)
    for var in ("TMPDIR", "TEMP", "TMP"):
        env[var] = str(BUILD.relative_to(ROOT))  # avoid non-ASCII absolute paths in MinGW as
    out = BUILD / (name + (".exe" if os.name == "nt" else ""))
    args = [cc, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-pedantic", "-save-temps=obj",
            "-IHost", "-IDomain", "-IStorage", "-IWeb", "-IBoard", "-IApp", "-DTR_HOST=1"]
    args += list(extra)
    args += [str(p) for p in sources] + ["-o", str(out.relative_to(ROOT)), "-lm"]
    subprocess.run(args, cwd=ROOT, env=env, check=True)
    return out


def base_sources():
    return [*sorted(Path("Domain").glob("*.c")), Path("Storage/journal.c"), Path("Host/simulation.c"),
            Path("Board/inputs.c"), Path("App/model.c"), Path("Web/at_mux.c")]


def demo_server():
    return build("http_demo", [*base_sources(), Path("Web/http.c"), Path("GNU/site.S"),
                               Path("Host/http_demo.c")])


def main():
    os.chdir(ROOT)
    for test in sorted(Path("Tests").glob("test_*.c")):
        target = build(test.stem, [*base_sources(), test])
        subprocess.run([target], check=True, timeout=30)
    return 0


if __name__ == "__main__":
    sys.exit(main())

