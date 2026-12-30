"""Collect notices from the exact modules in the compiled Windows core."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]


def go(*args):
    return subprocess.check_output(["go", *args], cwd=ROOT / "core", encoding="utf-8")


def read(path):
    return path.read_text(encoding="utf-8-sig", errors="replace").strip()


def section(name, body):
    return f"\n=== {name} ===\n\n{body}\n"


def collect_go(stage, out):
    info = json.loads(go("version", "-m", "-json", str(stage / "GrandpaVpnCore.exe")))
    if info["Path"] != "ThroneCore" or not info.get("Deps"):
        raise ValueError("unexpected Go binary")
    modules = info["Deps"]
    (out / "Go-modules.json").write_text(json.dumps(modules, indent=2), encoding="utf-8")
    cache = Path(go("env", "GOMODCACHE").strip())
    notices = [section(info["GoVersion"], read(Path(go("env", "GOROOT").strip()) / "LICENSE"))]
    missing = []
    for dep in modules:
        actual = dep.get("Replace", dep)
        name = actual["Path"] + "@" + actual["Version"]
        # Go escapes uppercase letters on case-insensitive file systems.
        folder = cache / re.sub("[A-Z]", lambda m: "!" + m[0].lower(), name)
        files = sorted(f for f in folder.iterdir() if f.is_file() and
                       f.name.lower().startswith(("license", "licence", "notice", "copying", "copyright")))
        if not files:
            missing.append(name)
        for path in files:
            notices.append(section(name + "/" + path.name, read(path)))
    if missing:
        notices.append(section("No top-level notice found. Review before redistribution", "\n".join(missing)))
        print(f"Review {len(missing)} module(s) without a top-level notice in licenses/Go.txt")
    (out / "Go.txt").write_text("".join(notices), encoding="utf-8")
    return info["GoVersion"]


def collect_cpp(out):
    parts = []
    for name in ("3rdparty/simple-protobuf/LICENSE", "3rdparty/SQLiteCpp/LICENSE.txt", "res/icon/lucide/LICENSE"):
        parts.append(section(name, read(ROOT / name)))
    for name in ("quirc/quirc.h", "qrcodegen.hpp"):
        header, end, _ = read(ROOT / "3rdparty" / name).partition("*/")
        if not end:
            raise ValueError(name)
        parts.append(section(name, header + end))
    mono = read(ROOT / "3rdparty/monocypher/monocypher.h")
    parts.append(section("Monocypher", mono.split("// Written in", 1)[0]))
    mit = read(ROOT / "3rdparty/simple-protobuf/LICENSE").split("\n\n", 2)[2]
    parts.append(section("fkYAML 0.5.0", "MIT License\nCopyright 2023-2026 Kensuke Fukutani\n\n" + mit))
    (out / "Cpp.txt").write_text("".join(parts), encoding="utf-8")


def main(stage):
    out = stage / "licenses"
    out.mkdir(exist_ok=True)
    version = collect_go(stage, out)
    collect_cpp(out)
    build = os.getenv("GITHUB_SHA", "local")
    repo = os.getenv("GITHUB_REPOSITORY")
    source = f"https://github.com/{repo}/tree/{build}" if repo else "local working tree"
    text = [
        "GrandpaVpn for Windows x64, modified from Throne (GNU GPL v3, see LICENSE).",
        "Changes include a one-button interface, automatic selection, recovery and Windows packaging.",
        "Throne source: https://github.com/throneproj/Throne/tree/56cc656a7d266d08d3807c53d982fd0a4b327f49",
        "GrandpaVpn source: " + source,
        "Project source snapshot and build scripts accompany the GitHub Actions artifacts.",
        "Go toolchain: " + version,
        "Qt SDK: " + os.getenv("QT_VERSION", "see SPDX files"),
        "Qt builds: https://github.com/throneproj/buildqt",
        "Rules: https://github.com/throneproj/routeprofiles",
        "See README.Throne.md, licenses/ and the source distribution for third-party components.",
    ]
    (out / "Build.txt").write_text("\n".join(text) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
