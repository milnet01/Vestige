#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""scripts/write_msi_files.py and build_wix.py: what goes into the Windows .msi, and that
WiX is built without its fee agreement (3D_E-S0803).

Run: python3 -I tests/test_msi_files.py
"""
import contextlib
import hashlib
import io
import pathlib
import re
import sys
import tempfile
import unittest
import urllib.error
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "scripts"))

import build_windows_msi  # noqa: E402  (their folder is added above)
import build_wix  # noqa: E402
import write_msi_files as msi  # noqa: E402

OURS = ROOT / "packaging" / "windows" / "wix"
STAGE = ["release-manifest.txt", "vestige.exe", "LICENSE", "assets/a.txt", "assets/deep/דגם 1.glb",
         "assets/deep/a.txt"]


def written(names, folder):
    for name in names:
        path = folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(name, encoding="utf-8")
    return msi.file_list(folder).getroot()


def every(root, kind):
    return list(root.iter(msi.tag(kind)))


class FileList(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.temp = pathlib.Path(temp.name)

    def test_every_file_is_named_once(self):
        root = written(STAGE, self.temp / "stage")
        sources = [f.get("Source") for f in every(root, "File")]
        self.assertEqual(sorted(sources),
                         sorted("$(StageDir)\\" + n.replace("/", "\\") for n in STAGE))
        ids = [e.get("Id") for e in root.iter() if e.get("Id") and e.tag != msi.tag("DirectoryRef")]
        self.assertEqual(len(ids), len(set(ids)))
        self.assertTrue(all(len(i) <= 72 for i in ids))

    def test_only_the_manifest_is_in_the_first_cabinet(self):
        root = written(STAGE, self.temp / "stage")
        first = [f.get("Name") for f in every(root, "File") if f.get("DiskId") == "1"]
        self.assertEqual(first, ["release-manifest.txt"])

    def test_a_folder_keeps_its_guid_whatever_is_in_it(self):
        def guids(root):
            return {c[0].get("Name"): c.get("Guid") for c in every(root, "Component")}
        before = guids(written(STAGE, self.temp / "one"))
        after = guids(written(["release-manifest.txt", "assets/deep/other.txt", "new/b.txt"],
                              self.temp / "two"))
        shared = before.keys() & after.keys()
        self.assertEqual(shared, {".", "release-manifest.txt", "assets", "assets/deep"})
        for name in shared:
            self.assertEqual(before[name], after[name])
        self.assertEqual(len(set(before.values())), len(before))
        # Later versions find the folder of earlier ones by it.
        self.assertEqual(before["assets"], "{C12810F0-A6A4-5CF7-B4C3-FD4D99F9C8F6}")

    def test_each_folder_is_removed_when_empty_and_has_a_registry_key_path(self):
        root = written(STAGE, self.temp / "stage")
        self.assertEqual(len(every(root, "RemoveFolder")), 3)
        for component in every(root, "Component"):
            keys = [e for e in component if e.get("KeyPath") == "yes"]
            self.assertEqual([(k.tag, k.get("Root")) for k in keys],
                             [(msi.tag("RegistryValue"), "HKCU")])


class Licence(unittest.TestCase):
    def test_the_whole_text_is_there_and_lines_become_paragraphs(self):
        self.assertIn("one two\\par\\par \\{three\\}\\u233?",
                      msi.rtf("one\ntwo\n\n{three}\N{LATIN SMALL LETTER E WITH ACUTE}\n"))
        text = (ROOT / "LICENSE").read_text(encoding="utf-8")
        shown = msi.rtf(text).replace("\\par", " ")
        self.assertIn(" ".join(text.split()[-20:]), " ".join(shown[:-1].split()))
        self.assertNotIn("\\cf", shown, "a colour would not follow a contrast theme")


def page(name, inner):
    """One of WiX's pages, as short as the script takes it."""
    return msi.ET.fromstring(f'<Wix xmlns="{msi.WXS}"><Fragment><UI><Dialog Id="{name}" Width="370" '
                             f'Height="270">{inner}</Dialog></UI></Fragment></Wix>')


class WizardPages(unittest.TestCase):
    LICENCE = ('<Control Id="BannerBitmap" Type="Bitmap" X="0" Y="0" Width="370" Height="44" />'
               '<Control Id="LicenseAcceptedCheckBox" Type="CheckBox" />'
               '<Control Id="Next" Type="PushButton" X="236" Y="243" Width="56" Height="17" '
               'DisableCondition="LicenseAccepted" EnableCondition="LicenseAccepted" />'
               '<Control Id="LicenseText" Type="ScrollableText" X="20" Y="60" Width="330" Height="140" />')

    def test_the_licence_page_asks_for_nothing(self):
        root = page("LicenseAgreementDlg", self.LICENCE)
        msi.change_page("LicenseAgreementDlg", root)
        controls = every(root, "Control")
        self.assertEqual([c.get("Id") for c in controls], ["LicenseText", "Next"])
        self.assertNotIn(b"LicenseAccepted", msi.ET.tostring(root))

    def test_a_page_that_wix_changed_stops_the_build(self):
        root = page("LicenseAgreementDlg", self.LICENCE.replace("LicenseAcceptedCheckBox", "Other"))
        with self.assertRaises(msi.UnknownWizard):
            msi.change_page("LicenseAgreementDlg", root)

    def test_text_beside_a_picture_takes_its_place(self):
        root = page("WelcomeDlg", '<Control Id="Bitmap" Type="Bitmap" X="0" Y="0" Width="370" Height="234" />'
                    '<Control Id="Title" Type="Text" X="135" Y="20" Width="220" Height="60" '
                    'Transparent="yes" />')
        msi.change_page("WelcomeDlg", root)
        self.assertEqual([c.attrib for c in every(root, "Control")],
                         [{"Id": "Title", "Type": "Text", "X": "30", "Y": "24", "Width": "384",
                           "Height": "54"}])

    def test_an_error_has_room_for_a_long_message(self):
        root = page("ErrorDlg", '<Control Id="ErrorText" Type="Text" X="48" Y="15" Width="205" Height="60" />'
                    '<Control Id="O" Type="PushButton" X="100" Y="80" Width="56" Height="17" />')
        msi.change_page("ErrorDlg", root)
        text, button = every(root, "Control")
        self.assertGreaterEqual(int(text.get("Height")), 120)
        self.assertGreaterEqual(int(button.get("Y")), int(text.get("Y")) + int(text.get("Height")))


class MicrosoftsRules(unittest.TestCase):
    def test_the_one_that_cannot_read_other_letters_runs_whenever_it_can(self):
        with tempfile.TemporaryDirectory() as folder:
            stage = pathlib.Path(folder)
            (stage / "model.glb").touch()
            self.assertNotIn("ICE30", build_windows_msi.rules_left_out(stage))
            (stage / "דגם.glb").touch()
            self.assertIn("ICE30", build_windows_msi.rules_left_out(stage))


def write_what_a_patch_expects(patch, folder):
    """The files a patch changes, as far as its text shows them; the rest is filled up."""
    files, lines = {}, None
    for line in patch.splitlines():
        if line.startswith("--- "):
            lines = files.setdefault(line[4:].split("\t")[0].removeprefix("a/"), [])
        elif line.startswith("@@ "):
            start = int(re.match(r"@@ -(\d+)", line)[1])
            lines += [f"filler {n}" for n in range(len(lines) + 1, start)]
        elif line.startswith((" ", "-")) and lines is not None:
            lines.append(line[1:])
    for name, lines in files.items():
        (folder / name).parent.mkdir(parents=True, exist_ok=True)
        (folder / name).write_bytes("\n".join([*lines, "the end", ""]).encode("utf-8"))


class Downloads(unittest.TestCase):
    DATA = b"what was asked for"
    HASH = hashlib.sha256(DATA).hexdigest()

    def fetch(self, *answers):
        """fetch() with these answers of the network, one for each try; how many it used."""
        with tempfile.TemporaryDirectory() as folder, \
                mock.patch.object(build_wix.urllib.request, "urlopen", side_effect=answers) as asked, \
                mock.patch("time.sleep"), contextlib.redirect_stdout(io.StringIO()):
            to = pathlib.Path(folder) / "file"
            build_wix.fetch("https://example.invalid/file", self.HASH, to)
            self.assertEqual(to.read_bytes(), self.DATA)
        self.assertTrue(all(call.kwargs.get("timeout") for call in asked.call_args_list))
        return asked.call_count

    def test_a_fault_of_the_network_is_tried_again(self):
        self.assertEqual(self.fetch(urllib.error.URLError("no route"), TimeoutError(), io.BytesIO(self.DATA)), 3)

    def test_it_gives_up_in_the_end(self):
        with self.assertRaises(SystemExit):
            self.fetch(*[urllib.error.URLError("no route")] * 20)

    def test_other_bytes_stop_the_build_at_once(self):
        with self.assertRaisesRegex(SystemExit, "sha256"):
            self.fetch(io.BytesIO(b"something else"), io.BytesIO(self.DATA))


class NoAgreement(unittest.TestCase):
    """WiX's makers ask a fee for what they built. We use their source, and accept nothing."""

    def test_nothing_here_accepts_the_agreement(self):
        places = [ROOT / "packaging/windows", ROOT / "scripts", ROOT / ".github"]
        accepts = re.compile(r"accept-?eula|eula\s+accept|wix7-osmf", re.IGNORECASE)
        found = [f"{path}: {line}" for place in places for path in place.rglob("*")
                 if path.suffix in {".py", ".sh", ".ps1", ".yml", ".csproj", ".config", ".wxs", ".txt", ".patch"}
                 and "__pycache__" not in path.parts
                 for line in path.read_text(encoding="utf-8").splitlines()
                 # The patch takes such lines out.
                 if accepts.search(line) and not (path.suffix == ".patch" and line.startswith("-"))]
        self.assertEqual(found, [])

    def test_the_patch_applies_whatever_line_ends_a_checkout_gave_it(self):
        ours = (OURS / "no-fee-agreement.patch").read_bytes().replace(b"\r\n", b"\n")
        with tempfile.TemporaryDirectory() as folder:
            temp = pathlib.Path(folder)
            for name, patch in (("lf", ours), ("crlf", ours.replace(b"\n", b"\r\n"))):
                source = temp / name
                write_what_a_patch_expects(ours.decode("utf-8"), source)
                eula = source / "src/wix/WixToolset.Core/CommandLine/EulaCommand.cs"
                eula.parent.mkdir(parents=True, exist_ok=True)
                eula.touch()
                (temp / "no-fee-agreement.patch").write_bytes(patch)
                with mock.patch.object(build_wix, "OURS", temp):
                    build_wix.take_out_the_agreement(source)
                self.assertNotIn("RequiresEulaAcceptance", "".join(
                    p.read_text(encoding="utf-8") for p in source.rglob("*.cs")))

    def test_git_leaves_the_patch_as_it_is(self):
        self.assertIn("*.patch -text", (ROOT / ".gitattributes").read_text(encoding="utf-8").splitlines())

    def test_the_build_names_no_package_and_no_place_to_get_one(self):
        project = (OURS / "wix.csproj").read_text(encoding="utf-8")
        self.assertNotRegex(project, r"<(PackageReference|Reference|ProjectReference|PackageDownload)\b")
        sources = msi.ET.parse(OURS / "nuget.config").getroot().find("packageSources")
        self.assertEqual([e.tag for e in sources], ["clear"])

    def test_every_download_is_checked(self):
        text = (ROOT / "scripts/build_wix.py").read_text(encoding="utf-8")
        self.assertEqual(len(re.findall(r'(?m)^\w+_URL = ', text)), 2)
        self.assertEqual(len(re.findall(r'(?m)^\w+_SHA256 = "[0-9a-f]{64}"$', text)), 2)
        self.assertEqual(text.count("urlopen("), 1)
        self.assertIn("if found != sha256:", text)


if __name__ == "__main__":
    unittest.main()
