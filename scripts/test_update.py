"""Failure-injection tests: the active release must survive every failed update."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from update import Updater
from platform_deps import missing_packages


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
        updater.stage(from_checkout=True)
        backup = updater.fallback()
        self.assertEqual(json.loads((backup / "release.json").read_text())["commit"], legacy)
        self.assertEqual((backup / "src/rasp_wav_player/dist/assets/player.js").read_text(), "old build")
        self.assertIn("node server.js", (backup / "src/package.json").read_text())


if __name__ == "__main__":
    unittest.main()
