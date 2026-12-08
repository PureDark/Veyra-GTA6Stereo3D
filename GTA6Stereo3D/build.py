from pathlib import Path
import argparse
import hashlib
import json
import subprocess

import final_color

ROOT = Path(__file__).resolve().parent
FEATURES = [
    "G6_ENABLE_DATA_MODE", "G6_ENABLE_VRIK", "G6_ENABLE_BVH_OBSERVER",
    "G6_ENABLE_WEAPON_AIM", "G6_ENABLE_POSE_OBSERVER", "G6_POSE_OBSERVER_NATIVE",
    "G6_ENABLE_BVH_QUERY",
]
LAYOUT = ["G6N_CONFIG_OFFSET=114688ull", "G6N_STATE_OFFSET=131072ull",
          "G6N_HISTORY_OFFSET=196608ull", "G6N_MODULE_BYTES=655360ull"]
REFERENCE = "6c420c508daa8a36c966b9d0cb498aeeecd58abf95b2f712ec88b896dccf1823"


def switches(names):
    return ["-D" + name if "=" in name else "-D" + name + "=1" for name in names]


def run(*args):
    return subprocess.check_output([str(x) for x in args], text=True, encoding="utf8")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def array(name, data, section=""):
    return f"static const unsigned char {name}[]{section}={{" + ",".join(map(str, data)) + "};\n"


def shader(tools, out, source, wave64=False):
    obj = out / (source.stem + ".o")
    raw = obj.with_suffix(".bin")
    flags = ["-mwavefrontsize64"] if wave64 else []
    run(tools / "clang", "-x", "assembler", "--target=amdgcn-amd-amdhsa",
        "-mcpu=gfx1013", *flags, "-c", source, "-o", obj)
    run(tools / "llvm-objcopy", "-O", "binary", "-j", ".text", obj, raw)
    return raw.read_bytes()


def includes(out):
    return [arg for path in [out, *(ROOT / n for n in ("temporal", "geometry", "aim", "pose"))]
            for arg in ("-I", path)]


def native_objects(tools, out, verify):
    objects = []
    manifest = json.loads((ROOT / "objects.json").read_text())
    for unit in manifest["objects"]:
        source = ROOT / unit["source"]
        obj = out / ("native-" + unit["name"] + ".o")
        flags = ["--target=x86_64-unknown-freebsd", "-fPIC"]
        if source.suffix == ".c":
            flags += ["-Oz", "-fvisibility=hidden", "-ffreestanding", "-fno-builtin",
                      "-fno-stack-protector", "-fno-asynchronous-unwind-tables", "-DG6_HISTORY_NATIVE",
                      "-Wall", "-Wextra", "-Werror", *includes(out)]
            flags += manifest["profiles"][unit["profile"]]
        run(tools / "clang", *flags, "-c", source, "-o", obj)
        if verify and digest(obj.read_bytes()) != unit["sha256"]:
            raise ValueError(f"Reference object mismatch for {source.name}")
        objects.append(obj)
    return objects


def build(args):
    out, tools, sdk = args.out.resolve(), args.llvm.resolve(), args.sdk.resolve()
    out.mkdir(parents=True, exist_ok=True)
    final_color.generate(args.inputs, out, tools)
    suffix = shader(tools, out, ROOT / "shaders/resolve_suffix.s")
    abi = shader(tools, out, ROOT / "shaders/resolve_abi_suffix.s")
    (out / "resolve_suffix.h").write_text("#pragma once\n#define G6_RESOLVE_HASH 0x1b49bd93u\n"
        + array("g6_resolve_entry", suffix[0x1aec:0x1af4]) + array("g6_resolve_suffix", abi[0x2000:])
        + array("g6_resolve_raw_suffix", suffix[0x2000:], ' __attribute__((section(".g6_vrik_rodata")))'))
    carrier = shader(tools, out, ROOT / "shaders/carrier.s", wave64=True)
    native = out / "native.elf"
    objects = native_objects(tools, out, args.verify_reference)
    run(tools / "ld.lld", "-e", "g6n_register", "-Bsymbolic", "-T", ROOT / "native.ld", *objects, "-o", native)
    if run(tools / "llvm-nm", "--undefined-only", native).strip() or "R_X86_" in run(tools / "llvm-readobj", "--relocations", native):
        raise RuntimeError("Native image contains unresolved symbols or relocations")
    raw = out / "native.bin"
    run(tools / "llvm-objcopy", "-O", "binary", native, raw)
    header = array("native_image", raw.read_bytes()) + array("shader_image", carrier)
    image = (args.inputs / "ps5-code-400000.bin").read_bytes()
    for name, (start, size, expected) in json.loads((ROOT / "signatures.json").read_text()).items():
        data = image[start:start + size]
        if digest(data) != expected:
            raise ValueError(f"Game text mismatch for {name}. Expected PPSA38500 01.002.001")
        header += array(name, data)
    header += "#define MARKER_OFFSET 12288u\n"
    symbols = {}
    for line in run(tools / "llvm-nm", "-n", native).splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[2].isidentifier():
            symbols[parts[2]] = int(parts[0], 16)
    for name, address in symbols.items():
        header += f"#define SYMBOL_{name} 0x{address:x}ull\n"
    (out / "temporal_images.h").write_text(header)
    flags = switches([*LAYOUT, *FEATURES, "G6_ENABLE_SHADOW_HISTORY", "G6_ENABLE_CAMERA_CONTROL",
                      "G6_ENABLE_HISTORY_OBSERVE", "G6_ENABLE_CONTEXT_OBSERVE", "G6_ENABLE_HISTORY_SPLIT",
                      "G6_TRACE_CAMERA_STARTUP=0", "G6_PRO_RT_EXPERIMENT"]) + includes(out)
    clang = tools / "clang"
    for test in ("temporal/test_installer.c", "tests/test_frame_timing.c"):
        exe = out / (Path(test).stem + ".exe")
        run(clang, "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
            "-Wno-ignored-attributes", "-D_CRT_SECURE_NO_WARNINGS", *flags, ROOT / test, "-o", exe)
        print(run(exe).strip().splitlines()[-1])
    obj, elf = out / "loader.o", out / "GTA6-Stereo3D.elf"
    run(clang, "--target=x86_64-sie-ps5", "-isystem", sdk / "target/include", "-fno-stack-protector",
        "-fPIC", "-fno-plt", "-femulated-tls", "-O2", "-Wall", "-Wextra", "-Werror",
        *flags, "-c", ROOT / "mod/temporal.c", "-o", obj)
    lib = sdk / "target/lib"
    run(tools / "ld.lld", "-m", "elf_x86_64", "-pie", "-T", sdk / "ldscripts/elf_x86_64.x",
        "--eh-frame-hdr", "-z", "max-page-size=0x4000", "--hash-style=gnu", "-L", lib,
        obj, lib / "crt1.o", "-lc", "-lkernel_web", "-lSceLibcInternal", "-lSceNet", "-o", elf)
    actual = digest(elf.read_bytes())
    print(f"{elf}\nSHA-256 {actual}")
    if args.verify_reference and actual != REFERENCE:
        raise SystemExit(f"Reference mismatch. Expected {REFERENCE}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Build the GTA VI stereo sender for PPSA38500 01.002.001.")
    parser.add_argument("--inputs", type=Path, required=True, help="Directory with the local game inputs listed in README")
    parser.add_argument("--sdk", type=Path, required=True, help="Installed ps5-payload-sdk")
    parser.add_argument("--llvm", type=Path, default=Path("C:/Program Files/LLVM/bin"))
    parser.add_argument("--out", type=Path, default=ROOT / "out")
    parser.add_argument("--verify-reference", action="store_true", help="Require a byte-identical reference ELF")
    build(parser.parse_args())
