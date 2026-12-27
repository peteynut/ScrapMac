"""Local smoke test for the release tools. Only temporary keys and synthetic apps are used."""
import os
from pathlib import Path
import plistlib
import shutil
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HERE))
import publish
import sparkle_key

SPARKLE = Path(os.environ.get("SPARKLE_TOOLS", HERE.parents[1] / "standalone-tools/sparkle")).resolve()


@unittest.skipUnless((SPARKLE / "bin/generate_appcast").exists(), "Stage Sparkle or set SPARKLE_TOOLS first")
class SmokeTest(unittest.TestCase):
    def test_release(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            public = sparkle_key.generate(root)
            key = root / "sparkle.key"
            self.assertEqual(key.stat().st_mode & 0o777, 0o600)
            app = root / "ScrapMac.app"
            contents = app / "Contents"
            binary = contents / "MacOS/ScrapMac"
            binary.parent.mkdir(parents=True)
            subprocess.run(["/usr/bin/clang", "-x", "c", "-", "-o", binary],
                           input=b"int main(void) { return 0; }", check=True)
            framework = contents / "Frameworks/Sparkle.framework"
            shutil.copytree(SPARKLE / "Sparkle.framework", framework, symlinks=True)
            base = "https://github.com/fixture/fixture/releases"
            info = dict(CFBundleIdentifier="local.fixture.ScrapMac", CFBundleName="ScrapMac",
                        CFBundleExecutable="ScrapMac", CFBundlePackageType="APPL",
                        SUFeedURL=base + "/latest/download/appcast.xml", SUPublicEDKey=public,
                        SURequireSignedFeed=True, SURequireFeedBundleIdentifier=True,
                        SUVerifyUpdateBeforeExtraction=True, LSMinimumSystemVersion="26.0")

            def build(number):
                info.update(CFBundleVersion=str(number), CFBundleShortVersionString=f"1.{number}")
                (contents / "Info.plist").write_bytes(plistlib.dumps(info))
                subprocess.run(["/usr/bin/codesign", "--force", "--sign", "-", app], check=True)

            build(1)
            one = root / "one"
            publish.publish(app, one, SPARKLE, "v1.1", key_file=key)
            self.assertEqual(sorted(p.name for p in one.iterdir()), ["ScrapMac-v1.1.zip", "appcast.xml"])
            prior = one / "ScrapMac-v1.1.zip"
            two = root / "two"
            with self.assertRaisesRegex(ValueError, "Increment"):
                publish.publish(app, two, SPARKLE, "v1.2", [prior], key)
            build(2)
            notes = root / "notes.txt"
            notes.write_text("Release notes for build 2.")
            publish.publish(app, two, SPARKLE, "v1.2", [prior], key, notes)
            feed = ET.parse(two / "appcast.xml")
            self.assertEqual(len(list(two.iterdir())), 3)
            self.assertIn(notes.read_text(), feed.findtext("./channel/item/description"))
            for enclosure in feed.iter("enclosure"):
                self.assertTrue(enclosure.attrib["url"].startswith(base + "/download/v1.2/"))
            delta, = two.glob("*.delta")
            self.assertLess(delta.stat().st_size, (two / "ScrapMac-v1.2.zip").stat().st_size)
            patched = root / "Patched.app"
            subprocess.run(["/usr/bin/ditto", "-x", "-k", prior, root / "old"], check=True)
            subprocess.run([SPARKLE / "bin/BinaryDelta", "apply", root / "old/ScrapMac.app", patched, delta],
                           check=True)
            subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict", patched], check=True)
            self.assertEqual((patched / "Contents/Info.plist").read_bytes(), (contents / "Info.plist").read_bytes())
            info["SUPublicEDKey"] = "wrong"
            build(3)
            with self.assertRaisesRegex(ValueError, "does not match"):
                publish.publish(app, root / "three", SPARKLE, "v1.3", key_file=key)
            self.assertFalse((root / "three").exists())


if __name__ == "__main__":
    unittest.main()
