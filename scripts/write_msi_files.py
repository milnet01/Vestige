#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Write the parts of the Windows .msi that are made anew for each build (3D_E-S0803, §4.4).

  write_msi_files.py <staged folder> <out.wxs>

writes the list of the staged folder's files, for packaging/windows/vestige.wxs.
scripts/build_windows_msi.py also takes from here the licence as the wizard shows it, and
the wizard's pages: WiX's own, changed so that people with low vision can use them.
"""
import copy
import hashlib
import pathlib
import sys
import uuid
import xml.etree.ElementTree as ET

WXS = "http://wixtoolset.org/schemas/v4/wxs"
MANIFEST = "release-manifest.txt"
# Fixed for ever: a folder's component must have the same GUID in every version.
FOLDER_IDS = uuid.UUID("02f29d57-bedd-4f0a-a7bb-a7e410ec5bb7")

ET.register_namespace("", WXS)


def tag(name: str) -> str:
    return f"{{{WXS}}}{name}"


def short_id(kind: str, path: str) -> str:
    """A name for one row: WiX allows few characters in it, and 72 of them."""
    return kind + hashlib.sha256(path.encode("utf-8")).hexdigest()[:32]


def add_component(group: ET.Element, folder: str, path: str) -> ET.Element:
    """One component. Windows Installer wants a registry value to know a per-user one by."""
    component = ET.SubElement(group, tag("Component"), {
        "Id": short_id("c", path), "Directory": folder,
        "Guid": "{" + str(uuid.uuid5(FOLDER_IDS, path)).upper() + "}"})
    ET.SubElement(component, tag("RegistryValue"), {
        "Root": "HKCU", "Key": "Software\\Vestige\\Msi\\Folders", "Name": path,
        "Type": "integer", "Value": "1", "KeyPath": "yes"})
    return component


def file_list(stage: pathlib.Path) -> ET.ElementTree:
    """A component for each folder, with its files, and one for the manifest alone, which is
    in the first cabinet, so that Windows Installer copies it first. StageDir comes on WiX's
    command line."""
    root = ET.Element(tag("Wix"))
    fragment = ET.SubElement(root, tag("Fragment"))
    group = ET.SubElement(fragment, tag("ComponentGroup"), {"Id": "AppFiles"})
    directories = {".": "APPFOLDER"}
    app = ET.SubElement(fragment, tag("DirectoryRef"), {"Id": "APPFOLDER"})
    elements = {".": app}
    for folder in [stage, *sorted(p for p in stage.rglob("*") if p.is_dir())]:
        path = folder.relative_to(stage).as_posix()
        if path != ".":
            parent = folder.parent.relative_to(stage).as_posix()
            directories[path] = short_id("d", path)
            elements[path] = ET.SubElement(elements[parent], tag("Directory"),
                                           {"Id": directories[path], "Name": folder.name})
        component = add_component(group, directories[path], path)
        # It asks for these rows below the user's own folder. Only an empty one goes.
        ET.SubElement(component, tag("RemoveFolder"), {
            "Id": short_id("r", path), "Directory": directories[path], "On": "uninstall"})
        for item in sorted(p for p in folder.iterdir() if not p.is_dir()):
            name = item.relative_to(stage).as_posix()
            owner, disk = component, "2"
            if name == MANIFEST:
                owner, disk = add_component(group, directories[path], name), "1"
            ET.SubElement(owner, tag("File"), {"Id": short_id("f", name), "Name": item.name,
                                               "Source": "$(StageDir)\\" + name.replace("/", "\\"),
                                               "DiskId": disk})
    ET.indent(root)
    return ET.ElementTree(root)


def rtf(text: str, half_points: int = 22) -> str:
    """Plain text as the RTF that the wizard's licence page takes, its lines joined to
    paragraphs. It names no colour, so it follows Windows' contrast themes."""
    paragraphs = [" ".join(part.split()) for part in text.split("\n\n") if part.strip()]
    lines = []
    for paragraph in paragraphs:
        line = ""
        for letter in paragraph:
            if letter in "\\{}":
                line += "\\" + letter
            elif ord(letter) < 128:
                line += letter
            else:
                units = letter.encode("utf-16-le")
                for low, high in zip(units[::2], units[1::2], strict=True):
                    code = low + 256 * high
                    line += f"\\u{code - 65536 if code > 32767 else code}?"
        lines.append(line)
    return ("{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0 Tahoma;}}\\fs" + str(half_points) + " "
            + "\\par\\par ".join(lines) + "}")


# WiX's wizard with a tree of options: src/ext/UI/wixlib in its source.
PAGES = ["BrowseDlg", "CancelDlg", "Common", "CustomizeDlg", "DiskCostDlg", "ErrorDlg",
         "ErrorProgressText", "ExitDialog", "FatalError", "FilesInUse", "LicenseAgreementDlg",
         "MaintenanceTypeDlg", "MaintenanceWelcomeDlg", "MsiRMFilesInUse", "OutOfDiskDlg",
         "OutOfRbDiskDlg", "PrepareDlg", "ProgressDlg", "ResumeDlg", "UserExit",
         "VerifyReadyDlg", "WaitForCostingDlg", "WelcomeDlg", "WixUI_FeatureTree"]
# Letters of 11 points instead of 8, as in the setup .exe, in a window that still fits on a
# screen at 225 %: WiX's pages have room to spare.
PAGE_SCALE = 1.2
LETTERS = {"8": "11", "9": "12", "12": "17"}


class UnknownWizard(Exception):
    """WiX's pages are not as this script knows them."""


def only(found: list, what: str) -> ET.Element:
    if len(found) != 1:
        raise UnknownWizard(f"{what}: {len(found)} found, not 1")
    return found[0]


def control(root: ET.Element, name: str) -> ET.Element:
    return only([c for c in root.iter(tag("Control")) if c.get("Id") == name], name)


def drop(root: ET.Element, unwanted) -> int:
    """Take out every element that unwanted() names; returns how many."""
    count = 0
    for parent in list(root.iter()):
        for child in list(parent):
            if unwanted(child):
                parent.remove(child)
                count += 1
    return count


def change_page(name: str, root: ET.Element) -> None:
    """Change one of WiX's pages in place."""
    # WiX repeats some parts for each kind of processor. ElementTree leaves that loop out, so
    # they are here once: for 64-bit Windows.
    for element in root.iter(tag("UI")):
        element.set("Id", element.get("Id", "").replace("$(WIXUIARCH)", "X64"))
        if not element.attrib["Id"]:
            del element.attrib["Id"]
    # A white picture behind the text: in a dark contrast theme the text is white too.
    pictures = drop(root, lambda e: e.tag == tag("Control") and e.get("Type") == "Bitmap")
    if name == "Common":
        binaries = drop(root, lambda e: e.tag == tag("Binary") and e.get("Id") in
                        ("WixUI_Bmp_Banner", "WixUI_Bmp_Dialog"))
        if binaries != 2:
            raise UnknownWizard(f"the two pictures: {binaries} found")
    elif name == "LicenseAgreementDlg":
        # The page is to read; the MIT licence asks for no consent.
        control(root, "LicenseAcceptedCheckBox")
        drop(root, lambda e: e.get("Id") == "LicenseAcceptedCheckBox")
        button = control(root, "Next")
        for condition in ("DisableCondition", "EnableCondition"):
            del button.attrib[condition]
        licence = control(root, "LicenseText")
        licence.set("Height", "165")
        # The first one has the keyboard: the arrow keys scroll it, and Enter goes on.
        page = only(list(root.iter(tag("Dialog"))), "the licence page")
        page.remove(licence)
        page.insert(0, licence)
    elif name == "CustomizeDlg":
        # An upgrade stays in its folder.
        button = control(root, "Browse")
        for condition in ("HideCondition", "DisableCondition"):
            button.set(condition, "Installed OR EARLIERFOLDER")
    elif name == "ErrorDlg":
        # Room for the message that Vestige is running, which would end in "...".
        page = only(list(root.iter(tag("Dialog"))), "the error page")
        for element in (page, control(root, "ErrorText")):
            element.set("Height", str(int(element.attrib["Height"]) + 45))
        for button in root.iter(tag("Control")):
            if button.get("Type") == "PushButton":
                button.set("Y", str(int(button.attrib["Y"]) + 45))
    elif name == "WixUI_FeatureTree":
        go_on = only([p for p in root.iter(tag("Publish"))
                      if "LicenseAccepted" in p.get("Condition", "")], "the licence's condition")
        del go_on.attrib["Condition"]
        for style in root.iter(tag("TextStyle")):
            style.set("Size", LETTERS[style.attrib["Size"]])
    for element in root.iter():
        # Only for text on a picture; its letters stay black in a dark contrast theme.
        element.attrib.pop("Transparent", None)
        if element.tag not in (tag("Dialog"), tag("Control")):
            continue
        # The text that stood beside the picture.
        if pictures and element.get("X") == "135" and element.get("Width") == "220":
            element.set("X", "25")
            element.set("Width", "320")
            if element.get("Id") == "Title":
                # It reached into the text below, and would now cover it.
                element.set("Height", "45")
        for side in ("X", "Y", "Width", "Height"):
            if side in element.attrib:
                element.set(side, str(round(int(element.attrib[side]) * PAGE_SCALE)))


def wizard_pages(wix_source: pathlib.Path) -> dict[str, ET.ElementTree]:
    """WiX's pages by name, changed."""
    pages = {}
    for name in PAGES:
        root = ET.parse(wix_source / "src/ext/UI/wixlib" / f"{name}.wxs").getroot()  # noqa: S314 (its hash was checked)
        change_page(name, root)
        pages[name] = ET.ElementTree(copy.deepcopy(root))
    return pages


def main() -> int:
    if len(sys.argv) != 3 or not (pathlib.Path(sys.argv[1]) / MANIFEST).is_file():
        print(__doc__, file=sys.stderr)
        return 2
    file_list(pathlib.Path(sys.argv[1])).write(sys.argv[2], encoding="utf-8", xml_declaration=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
