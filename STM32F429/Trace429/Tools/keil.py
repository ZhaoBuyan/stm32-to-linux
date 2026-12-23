"""Synchronise Trace429's Keil 5 targets after generating the MDK project in CubeMX.
Run only on a project copy. Keeps the generated linker, debug and target device settings.
"""
import argparse
from copy import deepcopy
from pathlib import Path
import xml.etree.ElementTree as ET

from build import ROOT, APP_DIRS, PROFILES, sources

MDK = ROOT / "MDK-ARM"
DEST = MDK / "Trace429.uvprojx"
NATIVE = MDK / "Trace429_AC5.uvprojx"


def add_group(groups, name, paths):
    group = ET.SubElement(groups, "Group")
    ET.SubElement(group, "GroupName").text = name
    files = ET.SubElement(group, "Files")
    for p in paths:
        f = ET.SubElement(files, "File")
        ET.SubElement(f, "FileName").text = p.name
        ET.SubElement(f, "FileType").text = {".c": "1", ".s": "2", ".h": "5"}[p.suffix]
        ET.SubElement(f, "FilePath").text = p.name if p.parent == MDK else "../"+p.relative_to(ROOT).as_posix()


def verify(project=DEST):
    tree = ET.parse(project)
    targets = tree.findall("./Targets/Target")
    assert [t.findtext("TargetName") for t in targets] == list(PROFILES)
    for t in targets:
        name = t.findtext("TargetName")
        defs = set(t.findtext(".//Cads/VariousControls/Define").split(","))
        assert defs & set(PROFILES.values()) == {PROFILES[name]}
        files = [n.text for n in t.iter("FilePath")]
        assert len(files) == len(set(files))
        for p in files:
            assert ":" not in p and (MDK/p).is_file(), p
        for path in t.findtext(".//Cads/VariousControls/IncludePath").split(";"):
            assert (MDK/path).is_dir(), path
        paths = {Path(p).name for p in files if p.endswith(".c")}
        assert paths == {p.name for p in sources() if p.suffix == ".c" and p.parts[0] != "GNU"}
        assert {"startup_stm32f429xx.s", "site.s"}.issubset(files)
        print(name, "Keil project OK:", len(paths), "C files and 2 assembly files")


def sync(source):
    xml = ET.parse(source)
    targets = xml.find("./Targets")
    t = targets.find("Target")
    if t.findtext(".//Device") != "STM32F429IGTx":
        raise ValueError("This project requires STM32F429IGTx")
    targets.clear()
    groups = t.find("Groups")
    # CubeMX versions may emit a second Core group with an absolute path on Windows.
    for group in list(groups):
        name = group.findtext("GroupName")
        if name.startswith(("Application/User/", "Trace429/")):
            groups.remove(group)
    add_group(groups, "Application/User/Core", sorted((ROOT/"Core/Src").glob("*.c")))
    for group in list(groups):
        if group.findtext("GroupName") == "Drivers/CMSIS":
            for f in group.findall("./Files/File"):
                if f.findtext("FileName") == "system_stm32f4xx.c":
                    group.find("Files").remove(f)
            if not group.findall("./Files/File"):
                groups.remove(group)
    for name in APP_DIRS:
        paths = sorted(p for p in (ROOT/name).glob("*") if p.suffix in (".c", ".h"))
        if name == "Web":
            paths.append(MDK/"site.s")
        add_group(groups, "Trace429/"+name, paths)
    for p in t.iter("IncludePath"):
        if p.text:
            p.text = ";".join(dict.fromkeys(p.text.split(";")+["../"+n for n in APP_DIRS]))
    for idx, (key, text) in enumerate((("pCCUsed", "5060960::V5.06 update 7 (build 960)::ARMCC"), ("uAC6", "0"))):
        elem = t.find(key)
        if elem is None:
            elem = ET.Element(key)
            t.insert(3+idx, elem)
        elem.text = text
    for name, define in PROFILES.items():
        node = deepcopy(t)
        node.find("TargetName").text = name
        common = node.find(".//TargetCommonOption")
        common.find("OutputDirectory").text = "Objects\\"+name+"\\"
        common.find("OutputName").text = "Trace429_"+name
        common.find("ListingPath").text = "Listings\\"+name+"\\"
        common.find("CreateHexFile").text = "1"
        common.find("CreateExecutable").text = "1"
        common.find("CreateLib").text = "0"
        common.find("BeforeMake/RunUserProg1").text = "0"
        common.find("BeforeMake/UserProg1Name").text = ""
        common.find("BeforeMake/nStopB1X").text = "0"
        common.find("AfterMake/RunUserProg2").text = "0"
        node.find(".//useUlib").text = "1"
        node.find(".//Cads/uC99").text = "1"
        node.find(".//Cads/VariousControls/Define").text = "USE_HAL_DRIVER,STM32F429xx,"+define
        targets.append(node)
    ET.indent(xml, space="  ")
    # The first project uses the native linker when a suitable MDK edition is available.
    # The default project builds the complete independent GNU firmware, plus an
    # AC5 static library of the project for compiler diagnostics in uVision.
    def save(dest):
        tmp = dest.with_suffix(".uvprojx.new")
        xml.write(tmp, xml_declaration=True, encoding="utf-8")
        verify(tmp)
        tmp.replace(dest)
    save(NATIVE)
    for target in targets:
        n = target.findtext("TargetName")
        c = target.find(".//TargetCommonOption")
        c.find("CreateExecutable").text = "0"
        c.find("CreateLib").text = "1"
        c.find("CreateHexFile").text = "0"
        c.find("BeforeMake/RunUserProg1").text = "1"
        c.find("BeforeMake/UserProg1Name").text = "python ..\\Tools\\build.py --target "+n
        c.find("BeforeMake/nStopB1X").text = "2"
        c.find("OutputDirectory").text = f"Objects\\GNU_{n}\\"
        c.find("OutputName").text = "Check_AC5_"+n
        c.find("ListingPath").text = f"Listings\\GNU_{n}\\"
    save(DEST)


if __name__ == "__main__":
    import os
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, default=DEST)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    orig = args.source.resolve()
    os.chdir(ROOT)
    verify(orig) if args.check else sync(orig)
