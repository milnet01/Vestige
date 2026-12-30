# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Where everything stands on the pages of the .msi's wizard, and whether its text fits
(3D_E-S0803, §4.4).

Windows Installer measures a page in units that hang on the height of an old font of
Windows, "MS Sans Serif", and the letters in points. When Windows enlarges everything, that
old font does not grow in step. One unit should be one point; it can be as little as ROOM
of one. So each box here is large enough for its text even then.
"""
import re
import xml.etree.ElementTree as ET

# Points in a unit, at the worst. Measured from 100 to 250 %: 0.92 on Windows 10, 0.71 on
# Wine at 175 %, which is as good a warning of what another Windows may do.
ROOM = 0.7
# The letters' sizes in points: WiX's own size, and ours, as in the setup .exe.
LETTERS = {"8": "11", "9": "12", "12": "17"}
NORMAL, TITLE, BIGGER = 11, 12, 17
FONTS = {"WixUI_Font_Title": (TITLE, True), "WixUI_Font_Bigger": (BIGGER, False)}
WIDER = 1.04  # Windows rounds each letter to whole pixels: at most this much, from 125 % up
LINE_HEIGHT = 1.23  # of a line of Tahoma, for each point of its size, rounded up to a pixel

# The widths of Tahoma's letters from the space to "~", in thousandths of their size.
REGULAR = [int(width) for width in (
    "312 332 401 728 546 977 674 211 383 383 546 728 303 363 303 382 546 546 546 546 546 546 "
    "546 546 546 546 354 354 728 728 728 474 909 600 589 601 678 561 521 667 675 373 417 588 "
    "498 771 667 708 551 708 621 557 584 656 597 902 581 576 559 383 382 383 728 546 546 525 "
    "553 461 553 526 318 553 558 229 282 498 229 840 558 543 553 553 360 446 334 558 498 742 "
    "495 498 444 480 382 480 728").split()]
BOLD = [int(width) for width in (
    "293 343 489 818 637 1199 781 275 454 454 637 818 312 431 312 577 637 637 637 637 637 637 "
    "637 637 637 637 363 363 818 818 818 566 920 685 686 667 757 615 581 745 764 483 500 696 "
    "572 893 771 770 657 770 726 633 612 739 675 1028 685 670 623 454 577 454 818 637 546 599 "
    "632 527 629 594 382 629 640 302 363 603 302 954 640 617 629 629 434 515 416 640 579 890 "
    "604 576 526 623 637 623 818").split()]
WIDEST = {False: max(REGULAR), True: max(BOLD)}  # what a letter outside ASCII counts for

Box = tuple[int, int, int, int]  # x, y, width, height

PAGE = (444, 336)  # it fits on a screen of 1080 lines at 200 %
BACK, NEXT, CANCEL = (216, 307, 67, 22), (283, 307, 67, 22), (365, 307, 67, 22)
FOOT: dict[str, Box] = {"BottomLine": (0, 301, 448, 0), "Cancel": CANCEL}
STEPS = {**FOOT, "Back": BACK, "Next": NEXT}
HEAD: dict[str, Box] = {"Title": (18, 4, 408, 22), "Description": (24, 26, 396, 40),
                        "BannerLine": (0, 68, 448, 0)}
# The pages that had a picture at their side.
FIRST_OR_LAST: dict[str, Box] = {**FOOT, "Back": BACK, "Next": NEXT, "Finish": NEXT,
                                 "Title": (24, 20, 396, 62), "Description": (24, 90, 396, 100)}
ERROR_BUTTON = (246, 280, 67, 22)
ACTION = (254, 307, 96, 22)
OPERATIONS = ("Install", "Change", "Repair", "Remove", "Update")

LAYOUT: dict[str, tuple[tuple[int, int], dict[str, Box]]] = {
    "BrowseDlg": (PAGE, {
        **HEAD, **FOOT, "OK": (288, 307, 67, 22),
        "ComboLabel": (24, 76, 70, 20), "DirectoryCombo": (96, 74, 252, 96),
        "WixUI_Bmp_Up": (358, 74, 24, 24), "NewFolder": (390, 74, 24, 24),
        "DirectoryList": (24, 104, 396, 134),
        "PathLabel": (24, 246, 396, 20), "PathEdit": (24, 268, 396, 26)}),
    "CancelDlg": ((340, 118), {
        "Icon": (18, 18, 29, 29), "Text": (58, 18, 264, 60),
        "Yes": (100, 84, 67, 22), "No": (173, 84, 67, 22)}),
    "CustomizeDlg": (PAGE, {
        **HEAD, **FOOT, "Reset": (12, 307, 70, 22), "DiskCost": (86, 307, 120, 22),
        "Back": (222, 307, 67, 22), "Next": (293, 307, 67, 22), "Cancel": (365, 307, 67, 22),
        "Text": (24, 71, 396, 20), "Tree": (24, 92, 396, 64),
        "ItemDescription": (24, 158, 396, 39), "ItemSize": (24, 198, 396, 39),
        "LocationLabel": (24, 240, 100, 20), "Browse": (341, 238, 79, 22),
        "Location": (24, 261, 396, 39)}),
    "DiskCostDlg": (PAGE, {
        **HEAD, "BottomLine": FOOT["BottomLine"], "OK": CANCEL,
        "Text": (24, 74, 396, 80), "VolumeList": (24, 158, 396, 136)}),
    "ErrorDlg": ((560, 314), {
        "ErrorIcon": (18, 16, 29, 29), "ErrorText": (58, 14, 484, 258),
        **dict.fromkeys("YACINOR", ERROR_BUTTON)}),
    "ExitDialog": (PAGE, {
        **FIRST_OR_LAST, "OptionalText": (24, 196, 396, 60),
        "OptionalCheckBox": (24, 262, 396, 24)}),
    "FatalError": (PAGE, FIRST_OR_LAST),
    "FilesInUse": (PAGE, {
        **HEAD, "BottomLine": FOOT["BottomLine"], "Retry": CANCEL,
        "Ignore": (282, 307, 67, 22), "Exit": (199, 307, 67, 22),
        "Text": (24, 74, 396, 80), "List": (24, 158, 396, 136)}),
    "LicenseAgreementDlg": (PAGE, {
        **HEAD, **STEPS, "LicenseText": (24, 74, 396, 220), "Print": (134, 307, 67, 22)}),
    "MaintenanceTypeDlg": (PAGE, {
        **HEAD, **STEPS,
        "ChangeButton": (48, 72, 96, 22), "ChangeText": (72, 95, 348, 40),
        "ChangeDisabledText": (72, 95, 348, 40),
        "RepairButton": (48, 138, 96, 22), "RepairText": (72, 161, 348, 60),
        "RepairDisabledText": (72, 161, 348, 60),
        "RemoveButton": (48, 226, 96, 22), "RemoveText": (72, 249, 348, 40),
        "RemoveDisabledText": (72, 249, 348, 40)}),
    "MaintenanceWelcomeDlg": (PAGE, FIRST_OR_LAST),
    "MsiRMFilesInUse": (PAGE, {
        **HEAD, **FOOT, "OK": (288, 307, 67, 22),
        "Text": (24, 74, 396, 80), "List": (24, 158, 396, 82),
        "ShutdownOption": (24, 246, 396, 50),
        # Within that group.
        "UseRM": (0, 0, 390, 22), "DontUseRM": (0, 25, 390, 22)}),
    "OutOfDiskDlg": (PAGE, {
        **HEAD, "BottomLine": FOOT["BottomLine"], "OK": CANCEL,
        "Text": (24, 74, 396, 100), "VolumeList": (24, 178, 396, 116)}),
    "OutOfRbDiskDlg": (PAGE, {
        **HEAD, "BottomLine": FOOT["BottomLine"], "No": CANCEL, "Yes": (288, 307, 67, 22),
        "Text": (24, 74, 396, 100), "VolumeList": (24, 178, 396, 116)}),
    "PrepareDlg": (PAGE, {
        **FIRST_OR_LAST, "Description": (24, 90, 396, 40),
        "ActionText": (24, 140, 396, 40), "ActionData": (24, 184, 396, 60)}),
    "ProgressDlg": (PAGE, {
        **STEPS, "BannerLine": HEAD["BannerLine"],
        **{f"Title{doing}": (24, 22, 396, 22)
           for doing in ("Installing", "Changing", "Repairing", "Removing", "Updating")},
        **{f"Text{doing}": (24, 78, 396, 40)
           for doing in ("Installing", "Changing", "Repairing", "Removing", "Updating")},
        "StatusLabel": (24, 126, 64, 20), "ActionText": (90, 126, 330, 40),
        "ProgressBar": (24, 172, 396, 14)}),
    "ResumeDlg": (PAGE, {
        **FOOT, "Title": FIRST_OR_LAST["Title"], "Description": FIRST_OR_LAST["Description"],
        "Install": ACTION, "InstallNoShield": ACTION, "Back": (183, 307, 67, 22)}),
    "UserExit": (PAGE, FIRST_OR_LAST),
    "VerifyReadyDlg": (PAGE, {
        **FOOT, "Back": (183, 307, 67, 22), "BannerLine": HEAD["BannerLine"],
        **{f"{operation}{shield}": ACTION for operation in OPERATIONS for shield in ("", "NoShield")},
        **{f"{operation}Title": (18, 22, 408, 22) for operation in OPERATIONS},
        **{f"{operation}Text": (24, 84, 396, 100) for operation in OPERATIONS}}),
    "WaitForCostingDlg": ((340, 118), {
        "Icon": (18, 18, 29, 29), "Text": (58, 18, 264, 60), "Return": (136, 84, 67, 22)}),
    "WelcomeDlg": (PAGE, {
        **FIRST_OR_LAST, "PatchDescription": FIRST_OR_LAST["Description"]}),
}

PROPERTIES = {
    "[ProductName]": "Vestige",
    "[WIXUI_EXITDIALOGOPTIONALCHECKBOXTEXT]": "Start Vestige",
    "[WIXUI_EXITDIALOGOPTIONALTEXT]": "",
}
A_FOLDER = "C:\\Users\\A long user name\\AppData\\Local\\Programs\\Vestige\\"
# What Windows Installer writes in a box while the wizard runs, at its longest.
SAMPLES = {
    # LONGEST_SETUP_MESSAGE in engine/update/setup_messages.h, with a folder in it, and where
    # the log is (app/setup_helper.cpp).
    "ErrorText": "\n\n".join(["words " * 27, A_FOLDER, "words " * 28, "The log is in:", A_FOLDER]),
    # The options of packaging/windows/vestige.wxs; a test compares them.
    "ItemDescription": "Opens a scene in Vestige when you double-click its file.",
    "Location": A_FOLDER,
    "ActionText": "Removing older versions of this application",
}


class UnknownWizard(Exception):
    """WiX's pages are not as these scripts know them, or a text does not fit."""


def lay_out(name: str, dialog: ET.Element) -> None:
    """Give a page and everything on it the places above."""
    size, boxes = LAYOUT[name]
    dialog.set("Width", str(size[0]))
    dialog.set("Height", str(size[1]))
    for element in dialog.iter():
        kind = element.tag.rpartition("}")[2]
        if kind not in ("Control", "RadioButton"):
            continue
        known = element.get("Id") if kind == "Control" else element.get("Value")
        if known not in boxes:
            raise UnknownWizard(f"{name}: {known} has no place in msi_wizard_layout.py")
        for side, value in zip(("X", "Y", "Width", "Height"), boxes[known], strict=True):
            element.set(side, str(value))


def width(text: str, size: int, bold: bool) -> float:
    """Of one line, in points."""
    letters = BOLD if bold else REGULAR
    return sum(letters[ord(c) - 32] if " " <= c <= "~" else WIDEST[bold] for c in text) * size * WIDER / 1000


def lines(text: str, size: int, bold: bool, room: float) -> int:
    """How many lines the text takes in a box that is `room` points wide."""
    count = 0
    for paragraph in text.split("\n"):
        line = ""
        count += 1
        for word in paragraph.split():
            longer = f"{line} {word}".strip()
            if line and width(longer, size, bold) > room:
                count += 1
                longer = word
            line = longer
    return count


def misfit(kind: str, text: str, box: tuple[float, float]) -> str:
    """What is wrong with a text in a box of this width and height in units; "" if it fits."""
    size, bold = NORMAL, False
    styled = re.match(r"\{\\(\w+)\}", text)
    if styled:
        size, bold = FONTS[styled[1]]
        text = text[styled.end():]
    text = re.sub("&(.)", r"\1", text)
    # The edge of a button; the box or circle to click on.
    beside = {"PushButton": 8, "CheckBox": 18, "RadioButton": 18}.get(kind, 0)
    room = box[0] * ROOM - beside
    widest = max((width(word, size, bold) for word in text.split()), default=0)
    if beside:  # it stays on one line
        widest = width(text, size, bold)
    if widest > room:
        return f"{widest:.0f} points wide in {room:.0f}: {text}"
    height = lines(text, size, bold, room) * size * LINE_HEIGHT
    if text and height > box[1] * ROOM:
        return f"{height:.0f} points high in {box[1] * ROOM:.0f}: {text}"
    return ""


def misfits(name: str, page: ET.Element, texts: dict[str, str]) -> list[str]:
    """The texts of a page that would be cut off. `texts` are WiX's and ours by their name."""
    found = []
    for element in page.iter():
        tag = element.tag.rpartition("}")[2]
        kind = element.get("Type", "") if tag == "Control" else tag if tag == "RadioButton" else ""
        if kind not in ("Text", "PushButton", "CheckBox", "RadioButton") or element.get("Icon") == "yes" \
                or element.get("Bitmap") == "yes":
            continue
        text = re.sub(r"!\(loc\.(\w+)\)", lambda found_name: texts[found_name[1]], element.get("Text", ""))
        for given, value in PROPERTIES.items():
            text = text.replace(given, value)
        known = element.get("Id") or element.get("Value", "")
        shown = [SAMPLES.get(known, text)]
        if known == "ItemSize":
            shown = [re.sub(r"\[[14]\]", "1000MB", re.sub(r"\[[23]\]", "2", value))
                     for text_name, value in texts.items()
                     if re.match("UITextSel(Parent|Child)Cost", text_name)]
        box = (int(element.attrib["Width"]), int(element.attrib["Height"]))
        found += [f"{name}, {known}: {wrong}" for wrong in (misfit(kind, one, box) for one in shown) if wrong]
    return found


def check_texts(pages: dict[str, ET.Element], texts: dict[str, str]) -> None:
    """Stop the build when a text of the wizard does not fit its box."""
    found = [line for name, page in pages.items() if name in LAYOUT for line in misfits(name, page, texts)]
    if found:
        raise UnknownWizard("these texts would be cut off:\n" + "\n".join(found))
