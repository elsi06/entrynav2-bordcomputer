"""Build the Bordcomputer app for EntryNav2 002.176.001 into the layout of entrynav2-store.json.

    python3 build.py [--emulator ../EntryEvo-Emulator] [--out dist]

Needs the prepared EntryEvo emulator next to the Store checkout: its ARM toolchain, the car's libraries it extracted
and the PluginApp framework archive of EntryNav2 Android Auto it pins.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import xml.etree.ElementTree as ET
import zipfile

HERE = Path(__file__).resolve().parent
NAME = "Bordcomputer"
CONNECTOR = "214"  # unique among plugins: Android Auto 210, the emulator's charge target 211, the Store 212
LOCALES = ("de", "en-UK", "en-US", "fr-FR", "fr-CA", "es-ES", "es-US", "it", "pt", "ru", "pl", "nl", "sv", "tr",
           "zh-CN", "ja", "ko")
TEXTS = {  # text id: (German, English)
    1: ("Bordcomputer", "On-board computer"),
    5: ("Live-Ansicht", "Live view"),
    7: (" ", " "),
}


def layout(package):
    root = ET.Element("pluginApps")
    app = ET.SubElement(root, "pluginApp", applicationType="Custom", applicationWeight="203", insertStateID="20",
                        insertAfterFocusID="2270", text="Bordcomputer")
    sub = ET.SubElement
    sub(sub(app, "entryButton", action="2", id="1", model="3", imageModel="4"), "properties")
    actions = sub(app, "actions")
    for action in (2, 21, 22, 23, 24, 26, 27):
        sub(actions, "raAction", id=str(action))
    sub(actions, "hmiAction", id="25", target="11")  # the live view
    models = sub(app, "models")
    for mid, tid in ((3, 1), (35, 5), (37, 7)):
        sub(sub(models, "textIdModel", id=str(mid), textId=str(tid)), "synonyms")
    sub(models, "imageIdModel", id="4", imageId="55001")
    sub(models, "imageIdModel", id="16", imageId="55003")
    for mid in (31, 32, 33, 34, 36, 38):  # the page lines, the demo and colour switches: text set by menu.cpp
        sub(models, "raDataModel", id=str(mid))
    sub(sub(app, "events"), "focusEvent", id="51", target="10")
    states = sub(app, "hmiStates")
    pages = sub(sub(states, "hmiState", id="10", text="Bordcomputer", textModel="3"), "components")
    for i in range(4):
        sub(pages, "button", id=str(61 + i), action=str(21 + i), model=str(31 + i))
    sub(pages, "button", id="65", action="25", model="35")
    sub(pages, "button", id="66", action="26", model="36")
    sub(pages, "button", id="67", action="27", model="38")
    # The live view: an inert state that holds iDrive's focus while the panel covers the screen. BACK leaves it.
    live = sub(sub(states, "hmiState", id="11", parentId="10", text=" ", textModel="37"), "components")
    image = sub(sub(live, "image", id="71", model="16"), "properties")
    for pid, value in ((2, "false"), (3, "true"), (9, "1"), (10, "1"), (20, "0"), (21, "0")):
        sub(image, "property", id=str(pid), value=value)
    ET.indent(root)
    ET.ElementTree(root).write(package / f"{NAME}.xml", encoding="utf-8", xml_declaration=True)
    with zipfile.ZipFile(package / f"{NAME}_ALL_Texts.zip", "w") as texts:
        for locale in LOCALES:
            lines = [f"100000={locale}"] + [f"{i}={de if locale == 'de' else en}" for i, (de, en) in TEXTS.items()]
            texts.writestr(zipfile.ZipInfo(locale + ".txt"), "\n".join(lines) + "\n")
    with zipfile.ZipFile(package / f"{NAME}_ALL_Images.zip", "w") as images:
        images.writestr(zipfile.ZipInfo("55001.png"), (HERE / "plugin/icon.png").read_bytes())
        images.writestr(zipfile.ZipInfo("55003.png"), (HERE / "plugin/blank.png").read_bytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--emulator", type=Path, default=HERE.parent / "EntryEvo-Emulator")
    parser.add_argument("--out", type=Path, default=HERE / "dist")
    args = parser.parse_args()
    emulator = args.emulator.resolve()
    out = args.out.resolve()
    sys.path.insert(0, str(emulator / "android_auto"))
    from build import arm_compiler
    from native_menu.build_menu import VERSION, SHA

    product = emulator / "build/product"
    entries = json.loads((product / "index.json").read_bytes())["entries"]

    def blob(name):
        return product / "blobs" / entries[name]["blob"]

    if out.exists():
        shutil.rmtree(out)
    plugin = out / "plugin"
    plugin.mkdir(parents=True)
    (out / "bin").mkdir()
    cc, *flags = arm_compiler()
    cxx = os.environ.get("ARM_CXX", str(cc).removesuffix("gcc") + "g++")
    hu = emulator / "build/hu-sysroot"
    panel = HERE / "panel"
    shared = [panel / "model.c", panel / "text.c"]
    warnings = ["-Wall", "-Wextra", "-Wno-unused-parameter"]
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        archive = emulator / f"build/android-auto/entrynav2-{VERSION.rsplit('.', 1)[0]}/source.tar.gz"
        if hashlib.sha256(archive.read_bytes()).hexdigest() != SHA:
            raise ValueError("Unexpected PluginApp framework archive")
        with tarfile.open(archive) as tar:
            def content(path):
                return tar.extractfile(f"EntryNav2-Android-Auto-{VERSION}/" + path).read()
            (tmp / "bmw_framework.cpp").write_bytes(content("hmiapp/bmw_framework.cpp"))
            header = content("hmiapp/bmw_framework.hpp")
            # The framework's header lacks the text model update the list lines need (as the Store adds it).
            marker = b"void updateModel(unsigned modelId, bool value);"
            assert header.count(marker) == 1
            header = header.replace(marker, marker + b"\n    void updateModel(unsigned, const BasicString<unsigned short>&);")
            (tmp / "bmw_framework.hpp").write_bytes(header)
            manifest = ET.fromstring(content("hmiapp/EntryAad.manifest").replace(b"EntryAad", NAME.encode()))
            manifest.find(".//pluginAppConnector/id").text = CONNECTOR
            ET.ElementTree(manifest).write(plugin / f"{NAME}.manifest", encoding="utf-8", xml_declaration=True)
            (plugin / "LICENSE.md").write_bytes(content("LICENSE.md"))
        (plugin / "NOTICE").write_text(
            "Required Notice: Copyright (c) 2026 Jiraiya43 - EntryNav2 (EntryEvo) Android Auto\n"
            f"PluginApp framework and adapted manifest from https://github.com/Jiraiya43/EntryNav2-Android-Auto/tree/v{VERSION}.\n"
            "PolyForm Noncommercial 1.0.0. See LICENSE.md.\n")
        layout(plugin)
        # The plugin: C++ inside the HMI, the shared C files compiled as C and linked in.
        objects = []
        for src in shared:
            obj = tmp / (src.stem + ".o")
            subprocess.run([cc, *flags, *warnings, "-fPIC", "-fvisibility=hidden", "-c", src, "-o", obj], check=True)
            objects.append(obj)
        libs = [blob("opt/hmi/lib/" + n) for n in ("libAppFramework.A.so", "libCoreFramework.A.so")]
        subprocess.run([cxx, *(f for f in flags if f not in ("-std=gnu11", "-no-pie")), *warnings,
                        "-std=c++11", "-fPIC", "-fvisibility=hidden", "-fvisibility-inlines-hidden", "-fno-exceptions",
                        "-fno-rtti", "-fno-sized-deallocation", "-shared", "-nostdlib", "-I", tmp, "-I", panel,
                        tmp / "bmw_framework.cpp", HERE / "plugin/menu.cpp", *objects, *libs,
                        "-l:libstdc++.so.6", "-lm", "-lrt", "-ldl", "-lc", "-Wl,-z,defs", "-Wl,--allow-shlib-undefined",
                        f"-Wl,-soname,lib{NAME}.so", "-o", plugin / f"lib{NAME}.so"], check=True)
    # The panel: plain C against the car's cairo and FreeType.
    subprocess.run([cc, *flags, *warnings, *(panel / n for n in ("main.c", "draw.c", "model.c", "text.c", "wl.c", "ilm.c")),
                    hu / "usr/lib/libcairo.so.2.11200.14", hu / "usr/lib/libfreetype.so.6.12.3",
                    "-ldl", "-lm", "-lrt", "-Wl,--allow-shlib-undefined",
                    f"-Wl,-rpath-link,{hu / 'usr/lib'}:{hu / 'lib'}", "-o", out / "bin/bordcomputer-panel"], check=True)
    print(out)


if __name__ == "__main__":
    main()
