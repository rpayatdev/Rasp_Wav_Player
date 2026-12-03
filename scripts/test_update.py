"""Failure-injection tests: the active release must survive every failed update."""
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from update import Updater
from platform_deps import build_requirements, install, missing_packages, prepare_mpv_header


class UpdateTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)
        self.updater = Updater(self.root)
        self.old = self.release("old")
        self.updater.activate(self.old)

    def tearDown(self):
        self.temporary.cleanup()

    def release(self, name):
        release = self.updater.releases / name
        release.mkdir()
        (release / "run.sh").write_text("#!/bin/sh\nexit 0\n")
        return release

    def source(self):
        (self.root / "CMakeLists.txt").write_text("# fixture")
        (self.root / "scripts").mkdir()
        (self.root / "scripts/platform_deps.py").write_text("")
        (self.root / "docs").mkdir()

    def test_F20_activation_and_rollback_are_complete_releases(self):
        new = self.release("new")
        self.updater.activate(new)
        self.assertEqual(self.updater.active(), new)
        self.assertEqual((self.updater.state / "previous").resolve(), self.old)
        self.updater.rollback()
        self.assertEqual(self.updater.active(), self.old)
        self.assertEqual((self.updater.state / "previous").resolve(), new)

    def test_R10_invalid_release_does_not_replace_active(self):
        with self.assertRaises(RuntimeError):
            self.updater.activate(self.root)
        self.assertEqual(self.updater.active(), self.old)

    def test_R10_missing_rollback_does_not_replace_active(self):
        with self.assertRaises(RuntimeError):
            self.updater.rollback()
        self.assertEqual(self.updater.active(), self.old)

    def test_R10_failed_atomic_switch_keeps_both_old_targets(self):
        previous, candidate = self.release("previous"), self.release("candidate")
        self.updater.link("previous", previous)
        original = self.updater.link
        def link(name, release):
            if name == "current":
                raise OSError("simulated full filesystem")
            original(name, release)
        with patch.object(self.updater, "link", side_effect=link):
            with self.assertRaises(OSError):
                self.updater.activate(candidate)
        self.assertEqual(self.updater.active(), self.old)
        self.assertEqual((self.updater.state / "previous").resolve(), previous)

    def test_R10_player_shared_lock_prevents_update(self):
        import fcntl
        with (self.updater.state / "update.lock").open("a") as player:
            fcntl.flock(player, fcntl.LOCK_SH)
            with self.assertRaises(RuntimeError):
                with self.updater.locked():
                    self.fail("must not acquire exclusive lock")

    def test_R10_failed_build_preserves_active(self):
        self.source()
        with patch("update.run"), patch.object(self.updater, "build", side_effect=RuntimeError("compiler failed")):
            with self.assertRaisesRegex(RuntimeError, "compiler failed"):
                self.updater.update(local=True)
        self.assertEqual(self.updater.active(), self.old)
        self.assertFalse(list(self.updater.state.glob("staging-*")))

    def test_R10_failed_dependency_install_preserves_active(self):
        self.source()
        with patch("update.run", side_effect=subprocess.CalledProcessError(1, "apt")):
            with self.assertRaises(subprocess.CalledProcessError):
                self.updater.update(local=True)
        self.assertEqual(self.updater.active(), self.old)

    def test_R10_success_only_activates_after_build_and_test(self):
        self.source()
        def build(source, prefix, build_dir):
            self.assertEqual(self.updater.active(), self.old)
            (prefix / "bin").mkdir(parents=True)
            (prefix / "bin/aos-player").write_text("fixture binary")
        with patch("update.run"), patch.object(self.updater, "build", side_effect=build):
            self.updater.update(local=True)
        self.assertNotEqual(self.updater.active(), self.old)
        self.assertEqual((self.updater.state / "previous").resolve(), self.old)
        manifest = json.loads((self.updater.active() / "release.json").read_text())
        self.assertEqual(manifest["engine"], "native")

    def test_R10_offline_preserves_active(self):
        with patch("update.output", return_value=""), patch("update.run", side_effect=subprocess.CalledProcessError(1, "git fetch")):
            with self.assertRaises(subprocess.CalledProcessError):
                self.updater.update()
        self.assertEqual(self.updater.active(), self.old)

    def test_F20_staging_does_not_build_or_install(self):
        revision = "1234" * 10
        with patch("update.output", return_value=revision), patch("update.run") as command, \
                patch.object(self.updater, "build") as build:
            self.updater.stage()
        self.assertEqual(self.updater.pending_revision(), revision)
        self.assertEqual(self.updater.active(), self.old)
        build.assert_not_called()
        self.assertEqual(command.call_count, 2)  # Git fetch and candidate validation

    def test_F20_ready_desktop_start_skips_update_and_build(self):
        binary = self.old / "bin/aos-player"
        binary.parent.mkdir()
        binary.touch()
        (self.old / "release.json").write_text(json.dumps({"engine": "native", "commit": "old"}))
        with patch("update.sys.platform", "linux"), patch("update.platform_info", return_value=("12", "armhf")), \
                patch("update.missing_packages", return_value={}), patch("update.runtime_requirements", return_value={}), \
                patch("update.verify_loader") as loader, patch("update.run") as command, \
                patch.object(self.updater, "exec_player") as execute:
            self.updater.launch([])
        loader.assert_called_once_with(binary)
        command.assert_not_called()
        execute.assert_called_once_with(self.old, [])

    def test_F20_bare_shortcut_uses_its_own_location(self):
        repository = Path(__file__).resolve().parents[1]
        shutil.copy2(repository / "aos.sh", self.root)
        shutil.copytree(repository / "scripts", self.root / "scripts",
                        ignore=shutil.ignore_patterns("__pycache__"))
        start = self.old / "run.sh"
        start.write_text('#!/bin/sh\ntest "$#" -eq 0 && printf "previous release started"\n')
        start.chmod(0o755)
        (self.old / "release.json").write_text(json.dumps({"engine": "browser"}))
        result = subprocess.run([self.root / "aos.sh"], cwd=self.root.parent,
                                capture_output=True, text=True, check=True)
        self.assertEqual(result.stdout, "previous release started")

    def test_F20_desktop_launcher_records_python_startup_failure(self):
        repository = Path(__file__).resolve().parents[1]
        shutil.copy2(repository / "aos.sh", self.root)
        (self.root / "scripts").mkdir()
        (self.root / "scripts/update.py").write_text("raise ImportError('startup fixture')\n")
        logs = self.updater.state / "logs"
        logs.mkdir()
        log = logs / "launcher.log"
        log.write_text("x" * (256 * 1024 + 1))
        result = subprocess.run([self.root / "aos.sh"], cwd=self.root.parent, capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("ImportError: startup fixture", log.read_text())
        self.assertEqual((logs / "launcher.log.1").stat().st_size, 256 * 1024 + 1)

    def test_F20_shell_entrypoints_use_utf8_with_ascii_locale(self):
        repository = Path(__file__).resolve().parents[1]
        (self.root / "scripts").mkdir()
        (self.root / "scripts/update.py").write_text(
            "import sys\nassert sys.flags.utf8_mode == 1\nprint('Größe ≥ 1')\n", encoding="utf-8")
        env = {**os.environ, "LC_ALL": "C", "PYTHONCOERCECLOCALE": "0",
               "PYTHONUTF8": "0", "PYTHONIOENCODING": "ascii"}
        for name in ("aos.sh", "aos_setup.sh"):
            with self.subTest(entrypoint=name):
                shutil.copy2(repository / name, self.root)
                result = subprocess.run([self.root / name], cwd=self.root.parent, env=env,
                                        capture_output=True, encoding="utf-8", check=True)
                self.assertEqual(result.stdout.strip(), "Größe ≥ 1")

    def test_F20_retry_after_package_failure_keeps_candidate(self):
        self.updater.pending.write_text(json.dumps({"commit": "new"}))
        with patch("update.platform_info"), patch("update.sys.stdin.isatty", return_value=False), \
                patch.object(self.updater, "report_failure"), patch.object(self.updater, "update",
                side_effect=RuntimeError("Paketinstallation abgelehnt")):
            with self.assertRaises(SystemExit):
                self.updater.setup_and_launch([])
        self.assertEqual(self.updater.active(), self.old)
        self.assertEqual(self.updater.pending_revision(), "new")

    def test_F20_rollback_consumes_pending_git_update(self):
        new = self.release("new")
        self.updater.activate(new)
        self.updater.pending.write_text(json.dumps({"commit": "candidate"}))
        self.updater.rollback()
        self.assertIsNone(self.updater.pending_revision())
        self.assertEqual(self.updater.active(), self.old)

    def test_F20_minimum_versions_include_missing_and_old_packages(self):
        packages = {"libmpv2": "0.35", "qt6-base-dev": "6.4", "libgpiod-dev": "1.6"}
        query = subprocess.CompletedProcess([], 1, "libmpv2\tinstalled\t0.32\nqt6-base-dev\tinstalled\t6.4.2\n", "")
        with patch("platform_deps.subprocess.run", return_value=query), patch("platform_deps.meets",
                side_effect=lambda version, _: version == "6.4.2"):
            self.assertEqual(missing_packages(packages), {"libmpv2": "0.35", "libgpiod-dev": "1.6"})

    def test_F20_dependency_install_reaches_apt_with_ascii_stdout(self):
        candidate = subprocess.CompletedProcess([], 0, "  Candidate: 0.35.1\n", "")
        with io.TextIOWrapper(io.BytesIO(), encoding="ascii") as console, \
                patch.object(sys, "stdout", console), patch.object(sys, "platform", "linux"), \
                patch("platform_deps.platform_info", return_value=("12", "armhf")), \
                patch("platform_deps.os.geteuid", return_value=0), \
                patch("platform_deps.missing_packages", side_effect=[{"libmpv-dev": "0.35"}, {}]), \
                patch("platform_deps.subprocess.run", return_value=candidate) as commands:
            install()
            self.assertIn(b"libmpv-dev >= 0.35", console.buffer.getvalue())
            commands.assert_any_call(["apt-get", "install", "--no-install-recommends", "--no-remove", "libmpv-dev"],
                                     check=True)

    def test_F20_dependency_install_reports_removals_before_installing(self):
        apt_update = subprocess.CompletedProcess([], 0)
        simulation = subprocess.CompletedProcess([], 0, "Remv existing-audio [1.0]\nPurg existing-gpio [2.0]\n", "")
        with patch.object(sys, "platform", "linux"), \
                patch("platform_deps.platform_info", return_value=("13", "armhf")), \
                patch("platform_deps.os.geteuid", return_value=0), \
                patch("platform_deps.missing_packages", return_value={"libmpv-dev": "0.35"}), \
                patch("platform_deps.subprocess.run", side_effect=[apt_update, simulation]) as commands:
            with self.assertRaisesRegex(RuntimeError, "existing-audio, existing-gpio"):
                install()
        self.assertEqual([call.args[0] for call in commands.call_args_list], [
            ["apt-get", "update"], ["apt-get", "-s", "install", "--no-install-recommends", "libmpv-dev"]])

    def test_F20_build_downloads_mpv_header_without_installing_dev_package(self):
        self.assertIn("libmpv2", build_requirements())
        self.assertNotIn("libmpv-dev", build_requirements())

        def dependency_command(args, **kwargs):
            if args[0] == "pkg-config":
                return subprocess.CompletedProcess(args, 1)
            if args[:2] == ["apt-get", "download"]:
                (kwargs["cwd"] / "libmpv-dev_0.40.0_armhf.deb").touch()
            elif args[:2] == ["dpkg-deb", "-x"]:
                client_header = args[3] / "usr/include/mpv/client.h"
                client_header.parent.mkdir(parents=True)
                client_header.write_text("client header")
            else:
                self.fail(f"Unexpected package command: {args}")
            return subprocess.CompletedProcess(args, 0)

        with patch("platform_deps.subprocess.run", side_effect=dependency_command) as commands:
            prepare_mpv_header(self.root)
            prepare_mpv_header(self.root)
        header = self.root / "build-deps/include/mpv/client.h"
        self.assertEqual(header.read_text(), "client header")
        downloads = [call.args[0] for call in commands.call_args_list if call.args[0][0] == "apt-get"]
        self.assertEqual(downloads, [["apt-get", "download", "libmpv-dev"]])

    @unittest.skipUnless(shutil.which("node"), "Legacy runtime requires Node")
    def test_F20_bootstrap_archives_legacy_after_pull(self):
        repo = self.root / "Checkout mit Leerzeichen"
        repo.mkdir()
        git = ["git", "-C", str(repo)]
        subprocess.run(git + ["init", "-q"], check=True)
        subprocess.run(git + ["config", "user.email", "fixture@example.com"], check=True)
        subprocess.run(git + ["config", "user.name", "AOS fixture"], check=True)
        (repo / "aos.sh").write_text("#!/bin/sh\n# chromium button.py\n")
        (repo / "package.json").write_text('{"scripts":{"start":"node server.js"}}')
        subprocess.run(git + ["add", "."], check=True)
        subprocess.run(git + ["commit", "-qm", "Legacy"], check=True)
        legacy = subprocess.check_output(git + ["rev-parse", "HEAD"], text=True).strip()
        (repo / "aos.sh").write_text("#!/bin/sh\n# native\n")
        (repo / "scripts").mkdir()
        (repo / "scripts/requirements.json").write_text("{}")
        subprocess.run(git + ["add", "."], check=True)
        subprocess.run(git + ["commit", "-qm", "New checkout"], check=True)
        dist = repo / "rasp_wav_player/dist/assets"
        dist.mkdir(parents=True)
        (dist / "player.js").write_text("old build")
        (dist.parent / "index.html").write_text('<script src="./assets/player.js"></script>')
        for module in ("express", "ws"):
            folder = repo / "node_modules" / module
            folder.mkdir(parents=True)
            (folder / "index.js").write_text("")
        updater = Updater(repo)
        result = subprocess.run([sys.executable, Path(__file__).with_name("update.py"), "--repo-root", repo, "--bootstrap"],
                                env={**os.environ, "PYTHONIOENCODING": "ascii"}, capture_output=True, encoding="utf-8")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(updater.pending_revision(), updater.checkout_revision())
        backup = updater.fallback()
        self.assertEqual(json.loads((backup / "release.json").read_text())["commit"], legacy)
        self.assertEqual((backup / "src/rasp_wav_player/dist/assets/player.js").read_text(), "old build")
        self.assertIn("node server.js", (backup / "src/package.json").read_text())


if __name__ == "__main__":
    unittest.main()
