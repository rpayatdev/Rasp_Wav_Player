"""Check the same minimum versions used by CMake and install only gaps."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

REQUIREMENTS = json.loads(Path(__file__).with_name("requirements.json").read_text())


def build_environment():
    env = os.environ.copy()
    if sys.platform == "darwin":
        brew = shutil.which("brew")
        prefix = subprocess.check_output([brew, "--prefix"], text=True).strip() if brew else "/opt/homebrew"
        env["CMAKE_PREFIX_PATH"] = prefix + os.pathsep + env.get("CMAKE_PREFIX_PATH", "")
        if brew:
            env["ICU_ROOT"] = subprocess.check_output([brew, "--prefix", "icu4c"], text=True).strip()
        extras = [str(p) for p in (Path(prefix) / "opt").glob("*/lib/pkgconfig")]
        env["PKG_CONFIG_PATH"] = os.pathsep.join(extras + [env.get("PKG_CONFIG_PATH", "")])
    return env


def platform_info():
    release = dict(line.split("=", 1) for line in Path("/etc/os-release").read_text().splitlines() if "=" in line)
    version = release.get("VERSION_ID", "").strip('"')
    architecture = subprocess.check_output(["dpkg", "--print-architecture"], text=True).strip()
    if version not in REQUIREMENTS["os_versions"] or architecture not in REQUIREMENTS["architectures"]:
        raise RuntimeError(f"Dieses Release benötigt Raspberry Pi OS Bookworm/Trixie (Debian 12/13). Gefunden: {version}, {architecture}.")
    return version, architecture


def runtime_requirements(version, binary=None):
    req = REQUIREMENTS
    packages = {name: req["qt"] for name in req["qml_packages"]}
    packages["libmpv2"] = req["mpv"]
    if os.environ.get("WAYLAND_DISPLAY"):
        packages["qt6-wayland"] = req["qt"]
    if version == "12":
        packages["libgpiod2"] = req["gpiod"]
    else:
        packages["libgpiod3"] = "2.0"
    if binary and shutil.which("readelf"):
        # A release built against a backport must keep its actual GPIO ABI.
        dependencies = subprocess.run(["readelf", "-d", str(binary)], capture_output=True, text=True)
        for soname, package in (("libgpiod.so.2", "libgpiod2"), ("libgpiod.so.3", "libgpiod3")):
            if f"[{soname}]" in dependencies.stdout and package not in packages:
                packages.pop("libgpiod2" if package == "libgpiod3" else "libgpiod3")
                packages[package] = "2.0" if package == "libgpiod3" else req["gpiod"]
    return packages


def build_requirements():
    req = REQUIREMENTS
    return {
        "build-essential": "", "cmake": req["cmake"], "pkg-config": "", "git": "",
        "libmpv2": req["mpv"], "libgpiod-dev": req["gpiod"], "libicu-dev": "",
        "qt6-base-dev": req["qt"], "qt6-declarative-dev": req["qt"],
        "qt6-wayland": req["qt"], "qt6-translations-l10n": "",
        "alsa-utils": "", "usbutils": "",
        **{name: req["qt"] for name in req["qml_packages"]},
    }


def meets(version, minimum):
    return bool(version) and (not minimum or subprocess.run(
        ["dpkg", "--compare-versions", version, "ge", minimum], check=False
    ).returncode == 0)


def missing_packages(packages):
    installed = subprocess.run(
        ["dpkg-query", "-W", "-f=${Package}\t${db:Status-Status}\t${Version}\n", *packages],
        capture_output=True, text=True, check=False,
    )
    versions = {
        name: version
        for line in installed.stdout.splitlines()
        if len(fields := line.split("\t")) == 3
        for name, status, version in [fields]
        if status == "installed"
    }
    return {name: minimum for name, minimum in packages.items() if not meets(versions.get(name), minimum)}


def verify_loader(binary):
    result = subprocess.run(["ldd", str(binary)], capture_output=True, text=True, check=False)
    if result.returncode or "not found" in result.stdout + result.stderr:
        raise RuntimeError("Dynamische Bibliotheken fehlen oder passen nicht zum Programm: "
                           + (result.stdout + result.stderr).strip())


def prepare_mpv_header(source):
    # libmpv-dev pulls in FFmpeg, JACK and PipeWire development packages.
    # The player only needs the public client header and the runtime library.
    if subprocess.run(["pkg-config", "--exists", f"mpv >= {REQUIREMENTS['mpv_client']}"],
                      check=False).returncode == 0:
        return
    header = source / "build-deps/include/mpv/client.h"
    if header.is_file():
        return
    header.parent.mkdir(parents=True, exist_ok=True)
    print("libmpv-Client-Header aus dem APT-Paket holen", flush=True)
    with tempfile.TemporaryDirectory(prefix="mpv-", dir=header.parent) as work:
        work = Path(work)
        subprocess.run(["apt-get", "download", "libmpv-dev"], cwd=work, check=True)
        packages = list(work.glob("libmpv-dev_*.deb"))
        if len(packages) != 1:
            raise RuntimeError("APT hat kein eindeutiges libmpv-dev-Paket heruntergeladen.")
        extracted = work / "extracted"
        subprocess.run(["dpkg-deb", "-x", packages[0], extracted], check=True)
        (extracted / "usr/include/mpv/client.h").replace(header)


def install(packages=None):
    if sys.platform == "darwin":
        if not shutil.which("cmake") or not shutil.which("pkg-config"):
            raise RuntimeError("Mac: cmake und pkg-config fehlen.")
        return
    version, architecture = platform_info()
    print(f"Raspberry-Pi-OS-Basis: Debian {version}, {architecture}", flush=True)
    packages = build_requirements() if packages is None else packages
    missing = missing_packages(packages)
    if not missing:
        return
    if os.geteuid() == 0:
        prefix = []
    elif sys.stdin.isatty() and shutil.which("sudo"):
        prefix = ["sudo"]
    else:
        raise RuntimeError("Für die fehlenden Pakete ist eine sichtbare sudo-Abfrage erforderlich.")
    print("Erforderliche Pakete:", ", ".join(f"{n} >= {v}" if v else n for n, v in missing.items()), flush=True)
    subprocess.run(prefix + ["apt-get", "update"], check=True)
    apt_env = {**os.environ, "LC_ALL": "C"}
    apt_options = ["install", "--no-install-recommends"]
    # In a dry run APT can print the proposed removals. The real install
    # still rejects them, including changes in the solver's plan.
    simulation = subprocess.run(["apt-get", "-s", *apt_options, *missing],
                                env=apt_env, capture_output=True, text=True, check=False)
    if simulation.returncode:
        detail = simulation.stderr.strip() or simulation.stdout.strip()
        raise RuntimeError(detail or "APT kann die Paketabhängigkeiten nicht auflösen.")
    removals = [line.split()[1] for line in simulation.stdout.splitlines()
                if line.startswith(("Remv ", "Purg "))]
    if removals:
        raise RuntimeError("APT würde " + ", ".join(removals) + " entfernen. Die Installation wurde abgebrochen.")
    for name, minimum in missing.items():
        policy = subprocess.check_output(["apt-cache", "policy", name], text=True, env=apt_env)
        candidate = next((line.split(":", 1)[1].strip() for line in policy.splitlines()
                          if line.strip().startswith("Candidate:")), "")
        if not candidate or candidate == "(none)" or not meets(candidate, minimum):
            raise RuntimeError(f"Kein passendes Paket für {name} (Minimum {minimum or 'verfügbar'}, Kandidat {candidate or 'keiner'}).")
    subprocess.run(prefix + ["apt-get", *apt_options, "--no-remove", *missing], check=True)
    remaining = missing_packages(packages)
    if remaining:
        raise RuntimeError("Nach der Installation fehlen weiterhin: " + ", ".join(remaining))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--runtime", type=Path)
    args = parser.parse_args()
    if args.runtime:
        release, _ = platform_info()
        install(runtime_requirements(release, args.runtime))
        verify_loader(args.runtime)
    else:
        install()
        if sys.platform == "linux":
            prepare_mpv_header(Path(__file__).resolve().parents[1])
