"""Reproducible Cortex-M4F build for both carriers. Needs Python 3.9+ and Arm GNU."""
from concurrent.futures import ThreadPoolExecutor
import argparse
from pathlib import Path
import os
import shutil
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
RT = Path("Middlewares/Third_Party/FreeRTOS/Source")
APP_DIRS = ["App", "Domain", "Storage", "Board", "Web"]
PORT = RT/"portable/GCC/ARM_CM4F"
INCLUDES = [*APP_DIRS, "Core/Inc", "Drivers/STM32F4xx_HAL_Driver/Inc",
            "Drivers/STM32F4xx_HAL_Driver/Inc/Legacy", "Drivers/CMSIS/Include",
            "Drivers/CMSIS/Device/ST/STM32F4xx/Include", RT/"include", RT/"CMSIS_RTOS_V2", PORT]
CPU = ["-mcpu=cortex-m4", "-mthumb", "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard"]
PROFILES = {"Stock": "TRACE_STOCK", "RevB": "TRACE_REVB"}


def sources():
    paths = []
    for folder in [*APP_DIRS, "Core/Src", "Drivers/STM32F4xx_HAL_Driver/Src", RT]:
        paths.extend(sorted(Path(folder).glob("*.c")))
    paths += [RT/"CMSIS_RTOS_V2/cmsis_os2.c", RT/"portable/MemMang/heap_4.c", PORT/"port.c",
              Path("GNU/syscalls.c"), Path("GNU/startup_stm32f429xx.s"), Path("GNU/site.S")]
    return paths


def check_vectors(firmware, html):
    code = firmware.read_bytes()
    words = struct.unpack_from("<100I", code)
    assert words[0] == 0x20030000 and words[1] & 1
    for irq in [1, 11, 14, 15, 16+8, 16+28, 16+37, 16+39, 16+54, 16+71]:
        pointer = words[irq]
        if not (pointer & 1 and 0x08000000 <= pointer < 0x08000000+len(code)):
            raise ValueError(f"bad vector {irq}: {pointer:08x}")
    if len({words[n] for n in [1, 11, 14, 15, 24, 44, 53, 55, 70, 87]}) != 10:
        raise ValueError("an application vector resolves to a shared default handler")
    if len(code) > 1024*1024 or code.count(html) != 1:
        raise ValueError("Flash size or embedded web content mismatch")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--target", choices=["both", *PROFILES], default="both")
    parser.add_argument("--bin", type=Path, help="Arm GNU bin directory")
    parser.add_argument("-j", "--jobs", type=int, default=4)
    args = parser.parse_args()
    env = os.environ.copy()
    local = ROOT / "Build" / "arm-gnu-bin.txt"
    if not args.bin and not shutil.which("arm-none-eabi-gcc") and local.is_file():
        args.bin = Path(local.read_text(encoding="utf-8-sig").strip())
    if args.bin:
        env["PATH"] = str(args.bin.resolve())+os.pathsep+env["PATH"]
    os.chdir(ROOT)
    prefix = "arm-none-eabi-"

    def tool(name):
        path = shutil.which(prefix+name, path=env["PATH"])
        if not path:
            raise SystemExit("Arm GNU Toolchain required. Add its bin directory to PATH or use --bin.")
        return path

    cc, objcopy, size = map(tool, ["gcc", "objcopy", "size"])
    print(subprocess.check_output([cc, "--version"], env=env, text=True).splitlines()[0], flush=True)
    # Some Windows Arm GNU distributions pass UTF-8 paths to an ANSI linker.
    # Resolve that compiler's multilib and use project-relative inputs in that case.
    portable_link = os.name == "nt" and not cc.isascii()
    def runtime_file(name):
        result = subprocess.check_output([cc, *CPU, "-print-file-name="+name], env=env)
        path = Path(result.decode("utf8").strip()).resolve()
        if not path.is_file():
            raise FileNotFoundError(name)
        if path.drive == ROOT.drive:
            relative = os.path.relpath(path, ROOT)
            if relative.isascii():
                return relative
        cache = Path("Build/Runtime")
        cache.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(path, cache/name)
        return cache/name

    html = Path("Web/index.html").read_bytes()
    files = sources()
    for board, macro in PROFILES.items():
        if args.target not in ("both", board):
            continue
        out = Path("Build") / board
        out.mkdir(parents=True, exist_ok=True)
        for key in ("TMPDIR", "TEMP", "TMP"):
            env[key] = str(out)
        print(f"Building {board} with {len(files)} translation units", flush=True)
        flags = [*CPU, "-Os", "-g1", "-pipe", "-ffunction-sections", "-fdata-sections",
                 "-fno-common", "-fstack-usage", "-DUSE_HAL_DRIVER", "-DSTM32F429xx",
                 "-D"+macro, "--specs=nano.specs", *["-I"+p for p in map(str, INCLUDES)]]

        def compile_one(p):
            obj = out / (p.name + ".o")
            more = ["-std=gnu11"] if p.suffix == ".c" else []
            if p.parts[0] in APP_DIRS or p.name == "syscalls.c":
                more += ["-Wall", "-Wextra", "-Werror", "-Wformat=2", "-Wshadow"]
            cmd = [cc, *flags, *more, "-c", p, "-o", obj]
            result = subprocess.run(cmd, env=env, capture_output=True)
            if result.stderr:
                print(result.stderr.decode(errors="replace").strip(), file=sys.stderr, flush=True)
            return obj, result.returncode

        with ThreadPoolExecutor(max_workers=max(1, min(args.jobs, 12))) as pool:
            compiled = list(pool.map(compile_one, files))
        if any(code for _, code in compiled):
            return 1
        objects = [obj for obj, _ in compiled]
        if len(set(objects)) != len(objects):
            raise RuntimeError("duplicate object basename")
        image = out / ("Trace429_"+board+".elf")
        start, libs, end = ["--specs=nano.specs", "--specs=nosys.specs"], ["-lc", "-lm", "-lnosys"], []
        if portable_link:
            start = ["-nostdlib", *map(runtime_file, ("crti.o", "crtbegin.o", "crt0.o"))]
            libs = list(map(runtime_file, ("libc_nano.a", "libm.a", "libnosys.a", "libgcc.a")))
            end = list(map(runtime_file, ("crtend.o", "crtn.o")))
        cmd = [cc, *CPU, *start, "-TGNU/stm32f429ig.ld",
               "-Wl,--gc-sections", "-Wl,--print-memory-usage", "-Wl,-Map="+str(image.with_suffix(".map")),
               *objects, "-Wl,--start-group", *libs, "-Wl,--end-group", *end, "-o", image]
        subprocess.run(cmd, env=env, check=True)
        subprocess.run([size, image], env=env, check=True)
        for ext, fmt in [(".hex", "ihex"), (".bin", "binary")]:
            subprocess.run([objcopy, "-O", fmt, image, image.with_suffix(ext)], env=env, check=True)
        check_vectors(image.with_suffix(".bin"), html)
        dst = Path("Firmware")
        dst.mkdir(exist_ok=True)
        for ext in (".hex", ".bin"):
            shutil.copyfile(image.with_suffix(ext), dst/image.with_suffix(ext).name)
        print(f"{board}: vectors and embedded HTML checked", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())

