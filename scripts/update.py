#!/usr/bin/env python3
"""Build immutable releases and switch the active symlink only after checks pass.

The checkout is never pulled/reset by this updater. Persistent state lives in
.aos; the previous browser release is retained only for whole-version rollback.
"""
import argparse
import contextlib
import datetime
import fcntl
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import uuid

from platform_deps import build_environment, missing_packages, platform_info, runtime_requirements, verify_loader


def run(args, **kwargs):
    print("+ " + " ".join(str(arg) for arg in args), flush=True)
    return subprocess.run([str(arg) for arg in args], check=True, **kwargs)


def output(args, **kwargs):
    return subprocess.check_output([str(arg) for arg in args], text=True, **kwargs).strip()


class Updater:
    def __init__(self, root):
        self.root = Path(root).resolve()
        self.state = self.root / ".aos"
        self.releases = self.state / "releases"
        self.releases.mkdir(parents=True, exist_ok=True)
        self.pending = self.state / "pending.json"

    @contextlib.contextmanager
    def locked(self):
        with (self.state / "update.lock").open("a") as lock:
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError as error:
                raise RuntimeError("Der Player oder ein Update läuft bereits. Player vor dem Update schließen.") from error
            yield

    def active(self):
        link = self.state / "current"
        return link.resolve() if link.is_symlink() and link.exists() else None

    def link(self, name, release):
        release = Path(release).resolve()
        if release.parent != self.releases.resolve() or not (release / "run.sh").is_file():
            raise RuntimeError("Ungültiges Release; die aktive Version bleibt unverändert.")
        temporary = self.state / ("." + name + "-" + uuid.uuid4().hex)
        try:
            temporary.symlink_to(os.path.relpath(release, self.state))
            os.replace(temporary, self.state / name)
        finally:
            temporary.unlink(missing_ok=True)

    def activate(self, release):
        old = self.active()
        previous_link = self.state / "previous"
        previous = previous_link.resolve() if previous_link.is_symlink() and previous_link.exists() else None
        try:
            if old and old != release:
                self.link("previous", old)
            self.link("current", release)
        except (OSError, RuntimeError):
            # Failure before the atomic current switch must not lose the old
            # rollback target either. Restore it where the filesystem permits.
            with contextlib.suppress(OSError, RuntimeError):
                if previous:
                    self.link("previous", previous)
                elif previous_link.is_symlink():
                    previous_link.unlink()
            raise

    def rollback(self):
        previous = self.state / "previous"
        if not previous.is_symlink() or not previous.exists():
            raise RuntimeError("Keine gesicherte Vorgängerversion vorhanden.")
        release = previous.resolve()
        self.activate(release)
        self.pending.unlink(missing_ok=True)
        print("Vorgängerversion aktiviert:", release.name)

    def archive(self, revision, destination):
        destination.mkdir(parents=True, exist_ok=True)
        archive = destination.parent / "source.tar"
        run(["git", "-C", self.root, "archive", "--format=tar", "--output", archive, revision])
        run(["tar", "-xf", archive, "-C", destination])
        archive.unlink()

    def backup_browser(self):
        if self.active() or not (self.root / "rasp_wav_player/dist/index.html").is_file():
            return
        marker = self.state / "previous"
        if marker.is_symlink() and marker.exists():
            return
        base = None
        recent = output(["git", "-C", self.root, "reflog", "-n", "25", "--format=%H"]).splitlines()
        for ref in dict.fromkeys(["HEAD", "ORIG_HEAD", *recent]):
            try:
                script = output(["git", "-C", self.root, "show", ref + ":aos.sh"], stderr=subprocess.DEVNULL)
                if "chromium" in script and "button.py" in script:
                    base = output(["git", "-C", self.root, "rev-parse", ref])
                    break
            except subprocess.CalledProcessError:
                pass
        if not base or not (self.root / "node_modules/express").is_dir():
            raise RuntimeError("Die Browserinstallation ist nicht vollständig sicherbar. Vor dem ersten Update die bisherige Installation einschließlich dist und node_modules sichern.")
        destination = self.releases / ("browser-" + base[:12])
        if not destination.exists():
            staging = Path(tempfile.mkdtemp(prefix="browser-backup-", dir=self.state))
            try:
                self.archive(base, staging / "src")
                shutil.copytree(self.root / "node_modules", staging / "src/node_modules", symlinks=True)
                shutil.copytree(self.root / "rasp_wav_player/dist", staging / "src/rasp_wav_player/dist", symlinks=True)
                self.check_browser(staging / "src")
                (staging / "run.sh").write_text('#!/bin/sh\nexec sh "$(dirname "$0")/src/aos.sh" "$@"\n')
                (staging / "run.sh").chmod(0o755)
                (staging / "release.json").write_text(json.dumps({"engine": "browser", "commit": base}))
                os.replace(staging, destination)
            finally:
                if staging.exists():
                    shutil.rmtree(staging)
        self.link("previous", destination)
        print("Browser-Vorgängerversion gesichert:", destination.name)

    @staticmethod
    def check_browser(source):
        dist = source / "rasp_wav_player/dist"
        index = (dist / "index.html").read_text(encoding="utf-8")
        for asset in re.findall(r'''(?:src|href)=["'](?:\./|/)?(assets/[^"'?#]+)''', index):
            if not (dist / asset).is_file():
                raise RuntimeError(f"Browser-Sicherung unvollständig: {asset} fehlt.")
        run(["node", "-e", "require.resolve('express'); require.resolve('ws')"], cwd=source)

    def active_manifest(self):
        release = self.active()
        if not release or not (release / "release.json").is_file():
            return {}
        return json.loads((release / "release.json").read_text())

    def stage(self, from_checkout=False):
        self.backup_browser()
        if from_checkout:
            revision = self.checkout_revision()
        else:
            run(["git", "-C", self.root, "fetch", "origin", "main"])
            revision = output(["git", "-C", self.root, "rev-parse", "FETCH_HEAD"])
        self.require_native_revision(revision)
        if self.active_manifest().get("commit") == revision:
            self.pending.unlink(missing_ok=True)
            print("Dieser Stand ist bereits installiert.")
            return
        temp = self.state / (".pending-" + uuid.uuid4().hex)
        try:
            temp.write_text(json.dumps({"commit": revision}) + "\n")
            os.replace(temp, self.pending)
        finally:
            temp.unlink(missing_ok=True)
        print("Git-Stand vorgemerkt. Die Installation erfolgt beim nächsten Klick auf den Player.")

    def checkout_revision(self):
        return output(["git", "-C", self.root, "rev-parse", "HEAD"])

    def require_legacy_closed(self):
        if sys.platform != "linux" or self.active_manifest().get("engine") == "native":
            return
        roots = [self.root]
        fallback = self.fallback()
        if fallback:
            roots.append(fallback / "src")
        gpio_scripts = {os.fsencode(root / "button.py") for root in roots}
        for process in Path("/proc").iterdir():
            if not process.name.isdecimal():
                continue
            try:
                cmdline = process / "cmdline"
                if cmdline.stat().st_uid != os.getuid():
                    continue
                args = cmdline.read_bytes().split(b"\0")
            except OSError:
                continue
            if args and Path(os.fsdecode(args[0])).name.startswith("python") and gpio_scripts.intersection(args[1:]):
                raise RuntimeError("Der bisherige Player verwendet noch den GPIO-Taster. Bitte schließen und erneut starten.")

    def require_native_revision(self, revision):
        if not re.fullmatch(r"[a-f0-9]{40,64}", revision):
            raise RuntimeError("Die vorgemerkte Git-Version ist ungültig.")
        run(["git", "-C", self.root, "cat-file", "-e", revision + ":scripts/requirements.json"])

    def pending_revision(self):
        if self.pending.is_file():
            return json.loads(self.pending.read_text())["commit"]
        if not self.active():
            # The old updater may have skipped its npm hook or been interrupted
            # after pulling the native files over the old checkout.
            revision = self.checkout_revision()
            self.require_native_revision(revision)
            return revision
        return None

    def build(self, source, prefix, build_dir):
        env = build_environment()
        run(["cmake", "-S", source, "-B", build_dir, "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_TESTING=ON",
             "-DCMAKE_INSTALL_PREFIX=" + str(prefix)], env=env)
        run(["cmake", "--build", build_dir, "--parallel", "1" if sys.platform == "linux" else "2"], env=env)
        test_env = env.copy()
        test_env.update(QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software", AOS_AUDIO_DRIVER="null")
        run(["ctest", "--test-dir", build_dir, "--output-on-failure"], env=test_env)
        run(["cmake", "--install", build_dir], env=env)
        test_env["AOS_DATA_DIR"] = str(build_dir / "smoke-data")
        run([prefix / "bin/aos-player", "--self-test"], env=test_env)

    def update(self, local=False, revision=None):
        self.backup_browser()
        if local:
            revision = "local-" + datetime.datetime.now(datetime.timezone.utc).strftime("%Y%m%dT%H%M%SZ")
        elif revision is None:
            run(["git", "-C", self.root, "fetch", "origin", "main"])
            revision = output(["git", "-C", self.root, "rev-parse", "FETCH_HEAD"])
        if not local:
            self.require_native_revision(revision)
        if shutil.disk_usage(self.state).free < 1024 ** 3:
            raise RuntimeError("Für den Build wird mindestens 1 GiB freier Speicher benötigt.")
        staging = Path(tempfile.mkdtemp(prefix="staging-", dir=self.state))
        try:
            source = staging / "source"
            if local:
                shutil.copytree(self.root, source, symlinks=True,
                    ignore=shutil.ignore_patterns(".git", ".aos", "node_modules", "build*", "dist", "logs", "__pycache__"))
            else:
                self.archive(revision, source)
            if not (source / "CMakeLists.txt").is_file():
                raise RuntimeError("Der gewählte Git-Stand enthält keine native Anwendung.")
            # Dependencies may change between releases; execute the candidate's
            # installer only after its complete source has been staged.
            run([sys.executable, source / "scripts/platform_deps.py"])
            prefix = staging / "release"
            self.build(source, prefix, staging / "build")
            shutil.copytree(source / "scripts", prefix / "tools", ignore=shutil.ignore_patterns("__pycache__"))
            shutil.copytree(source / "docs", prefix / "docs")
            (prefix / "run.sh").write_text('#!/bin/sh\nexec "$(dirname "$0")/bin/aos-player" "$@"\n')
            (prefix / "run.sh").chmod(0o755)
            (prefix / "release.json").write_text(json.dumps({"engine": "native", "commit": revision, "version": "2.0.0"}, indent=2))
            destination = self.releases / (revision[:24] + "-" + uuid.uuid4().hex[:8])
            os.replace(prefix, destination)
            self.activate(destination)
            print("Native Version aktiviert:", destination.name)
            print("Vor einem Auftritt den Gerätetest aus docs/ACCEPTANCE.md durchführen.")
        finally:
            shutil.rmtree(staging, ignore_errors=True)

    def fallback(self, prefer_previous=False):
        active = self.active()
        if active and not prefer_previous:
            return active
        previous = self.state / "previous"
        return previous.resolve() if previous.is_symlink() and (previous / "run.sh").is_file() else None

    def launch(self, args):
        active = self.active()
        manifest = self.active_manifest()
        binary = active / "bin/aos-player" if active else None
        pending = self.pending_revision() if sys.platform == "linux" else None
        if pending and pending == manifest.get("commit"):
            pending = None
        repair = False
        if sys.platform == "linux" and binary and manifest.get("engine") == "native" and not pending:
            version, _ = platform_info()
            repair = bool(missing_packages(runtime_requirements(version, binary)))
            if not repair:
                try:
                    verify_loader(binary)
                except RuntimeError as error:
                    print(str(error), file=sys.stderr)
                    repair = True
        if pending or repair:
            if not sys.stdin.isatty():
                terminal = shutil.which("x-terminal-emulator")
                if not terminal or not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
                    raise RuntimeError("Für die Installation ist ein Desktop-Terminal mit sudo erforderlich.")
                command = [terminal, "-T", "AOS WAV Player - Installation", "-e",
                           sys.executable, Path(__file__).resolve(), "--repo-root", self.root,
                           "--setup-and-launch", "--", *args]
                run(command)
                return
            self.setup_and_launch(args)
            return
        self.exec_player(active, args)

    def setup_and_launch(self, args):
        repairing = False
        try:
            with self.locked():
                revision = self.pending_revision()
                if revision and revision != self.active_manifest().get("commit"):
                    self.backup_browser()
                    self.require_legacy_closed()
                    platform_info()
                    self.update(revision=revision)
                    self.pending.unlink(missing_ok=True)
                elif self.active_manifest().get("engine") == "native":
                    repairing = True
                    active = self.active()
                    binary = active / "bin/aos-player"
                    if binary.is_file():
                        run([sys.executable, active / "tools/platform_deps.py", "--runtime", binary])
                    else:
                        revision = self.active_manifest()["commit"]
                        self.update(local=revision.startswith("local-"), revision=revision)
        except (RuntimeError, OSError, subprocess.CalledProcessError) as error:
            self.report_failure(error)
            fallback = self.fallback(prefer_previous=repairing)
            if sys.stdin.isatty():
                prompt = "Bisherige Version starten? [J/n] " if fallback else "Eingabetaste zum Schließen … "
                try:
                    answer = input(prompt).strip().lower()
                except EOFError:
                    answer = "n"
                if fallback and answer in ("", "j", "ja"):
                    self.exec_player(fallback, args)
            raise SystemExit(1)
        self.exec_player(self.active(), args)

    def exec_player(self, active, args):
        program = active / "run.sh" if active else self.root / "build/aos-player"
        if not os.access(program, os.X_OK):
            raise RuntimeError("Der Player ist noch nicht installiert. Bitte den Update-Shortcut öffnen.")
        os.environ["AOS_DATA_DIR"] = str(self.state)
        os.execv(program, [str(program), *args])

    def report_failure(self, error):
        message = f"AOS WAV Player: {error}"
        print(message, file=sys.stderr, flush=True)
        logdir = self.state / "logs"
        logdir.mkdir(exist_ok=True)
        log = logdir / "startup.log"
        if log.exists() and log.stat().st_size > 256 * 1024:
            log.replace(log.with_suffix(".log.1"))
        with log.open("a", encoding="utf-8", errors="backslashreplace") as file:
            file.write(f"{datetime.datetime.now().astimezone().isoformat()} {message}\n")
        if not sys.stdin.isatty() and shutil.which("notify-send"):
            with contextlib.suppress(OSError, subprocess.TimeoutExpired):
                subprocess.run(["notify-send", "AOS WAV Player", str(error)[:700]], timeout=5, check=False)


def main():
    parser = argparse.ArgumentParser(description="Nativen WAV-Player sicher aktualisieren")
    parser.add_argument("--repo-root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--local", action="store_true", help="Arbeitsverzeichnis statt GitHub-Stand bauen")
    parser.add_argument("--rollback", action="store_true")
    parser.add_argument("--bootstrap", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--launch", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--setup-and-launch", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("player_args", nargs=argparse.REMAINDER, help=argparse.SUPPRESS)
    args = parser.parse_args()
    updater = Updater(args.repo_root)
    try:
        player_args = args.player_args[1:] if args.player_args[:1] == ["--"] else args.player_args
        if args.launch:
            updater.launch(player_args)
        elif args.setup_and_launch:
            updater.setup_and_launch(player_args)
        else:
            with updater.locked():
                if args.rollback:
                    updater.rollback()
                elif args.local:
                    updater.update(local=True)
                    updater.pending.unlink(missing_ok=True)
                else:
                    updater.stage(from_checkout=args.bootstrap)
    except (RuntimeError, OSError, subprocess.CalledProcessError) as error:
        updater.report_failure(error)
        return 1
    return 0


if __name__ == "__main__":
    # A desktop terminal can start the installer with its own environment.
    os.environ.update(PYTHONUTF8="1", PYTHONIOENCODING="utf-8")
    sys.stdout.reconfigure(encoding="utf-8", errors="backslashreplace")
    sys.stderr.reconfigure(encoding="utf-8", errors="backslashreplace")
    sys.exit(main())
