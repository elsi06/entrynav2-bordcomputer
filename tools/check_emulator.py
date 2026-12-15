"""Install the built app into a disposable EntryEvo emulator disk, open it with the emulated controller and take
screenshots of the list with the panel, the other pages and the live view.

    python3 tools/check_emulator.py OUTPUT_DIR [--emulator ...] [--base ...] [--steps N]

Run build.py first. The demo mode is switched on in the disk, since the emulator has no car sending values.
"""
import argparse
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from types import SimpleNamespace

HERE = Path(__file__).resolve().parent.parent
PLUGIN = "/opt/hmi/data/ro/Plugins/bordcomputer"
APP = "/opt/entry-store-apps/bordcomputer/active"
DATA = "/var/local/data/entry-store-apps/bordcomputer"


def install(product_vm, base, disk):
    subprocess.run(["cp", "-c", base, disk], check=True)
    result = subprocess.run([product_vm.E2 / "e2fsck", "-p", disk], capture_output=True, text=True)
    if result.returncode not in (0, 1):
        raise RuntimeError(result.stdout + result.stderr)
    debugfs = product_vm.E2 / "debugfs"
    quote = product_vm.quote
    package = HERE / "dist"
    with tempfile.NamedTemporaryFile("w", suffix=".demo", delete=False) as demo:
        demo.write("1\n")
    commands = []
    for directory in ("/opt/hmi/data/ro/Plugins", PLUGIN, "/opt/entry-store-apps", "/opt/entry-store-apps/bordcomputer",
                      APP, APP + "/bin", "/var/local/data/entry-store-apps", DATA):
        commands.append(f"mkdir {directory}")
    files = {f"{PLUGIN}/{f.name}": f for f in sorted((package / "plugin").iterdir())}
    files[f"{APP}/bin/bordcomputer-panel"] = package / "bin/bordcomputer-panel"
    files[f"{DATA}/demo"] = Path(demo.name)
    for target, src in files.items():
        commands.append(f"write {quote(str(src))} {target}")
        if src.suffix == ".so" or src.name == "bordcomputer-panel":
            commands.append(f"set_inode_field {target} mode 0100755")
    result = subprocess.run([debugfs, "-w", "-f", "-", disk], input="\n".join(commands) + "\n", text=True,
                            capture_output=True, check=True)
    # "mkdir" of a directory that exists already is fine; anything else is not.
    errors = [line for line in result.stderr.splitlines()
              if not line.startswith("debugfs ") and "already exists" not in line]
    if errors:
        raise RuntimeError("\n".join(errors))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("output", type=Path)
    parser.add_argument("--emulator", type=Path, default=HERE.parent / "EntryEvo-Emulator")
    parser.add_argument("--base", type=Path)
    parser.add_argument("--steps", type=int, default=3,
                        help="list lines from the MEDIA menu's first line down to the Bordcomputer entry")
    parser.add_argument("--explore", action="store_true", help="only screenshot the MEDIA menu step by step")
    parser.add_argument("--debug", action="store_true", help="only start the panel by hand and show its output")
    args = parser.parse_args()
    emulator = args.emulator.resolve()
    sys.path.insert(0, str(emulator))
    import product_vm
    base = args.base or emulator / "build/android-auto/entryevo-aa-idrive-lautsprecher.ext4"
    output = args.output.resolve()
    output.mkdir(parents=True)
    setup = (emulator / "android_auto/hmi.cmds").read_text().split("#screenshot")[0]
    logs = (f"$BB grep -a Bordcomputer /run/hmi.log | $BB tail -n 20\n"
            f"$BB cat {DATA}/panel.log\n"
            f"/usr/bin/LayerManagerControl get layer 0x80000000\n"
            f"/usr/bin/LayerManagerControl get surface 0x7eb0c001\n")
    turn = "lab_knob_turn -1\n#sleep 1\n"  # counter-clockwise moves down the list
    if args.debug:
        controls = (f"$BB ls -la {DATA} /var/local/data/entry-store-apps {APP}/bin\n"
                    f"( $BB printf 'demo 1\\nshow panel 0\\n'; $BB sleep 6 ) | {APP}/bin/bordcomputer-panel; echo rc=$?\n"
                    f"$BB ldd {APP}/bin/bordcomputer-panel\n")
    elif args.explore:
        controls = "lab_hardkey_press MEDIA\n#sleep 4\nlab_knob_init\n#screenshot\n" + (turn + "#screenshot\n") * 5
    else:
        down = turn
        controls = ("lab_hardkey_press MEDIA\n#sleep 4\nlab_knob_init\n" + turn * abs(args.steps) +
                    "#screenshot\nlab_knob_press\n#sleep 2\n#screenshot\n#sleep 3\n#screenshot\n#sleep 3\n#screenshot\n"  # the list opening
                    + "lab_knob_press\n#sleep 6\n#screenshot\n"                 # select: the overview page
                    + down + "lab_knob_press\n#sleep 6\n#screenshot\n"          # energy
                    + down + "lab_knob_press\n#sleep 6\n#screenshot\n"          # trip
                    + down + "lab_knob_press\n#sleep 6\n#screenshot\n"          # drive
                    + down + "lab_knob_press\n#sleep 10\n#screenshot\n"         # live view
                    + logs
                    + "lab_hardkey_press BACK\n#sleep 6\n#screenshot\n"         # back to the list
                    + "lab_hardkey_press BACK\n#sleep 6\n#screenshot\n"          # out: the panel must go
                    + "lab_hardkey_press MEDIA\n#sleep 6\n#screenshot\n")
    controls += logs
    with tempfile.TemporaryDirectory(dir=output) as tmp:
        disk = Path(tmp) / "check.ext4"
        install(product_vm, base, disk)
        script = output / "commands"
        script.write_text(setup + controls)
        options = SimpleNamespace(commands=script, probe=False, width=1280, height=480, display="none")
        product_vm.run(options, run_dir=output, persistent_image=disk)
    log = (output / "shell-run.log").read_text(errors="replace")
    if "timed out" in log or re.search(r"^__LAB_DONE_\d+__ status=(?!0$)\d+", log, re.M):
        print(f"Some guest command failed. See {output / 'shell-run.log'}")
    print(f"Screenshots in {output}")


if __name__ == "__main__":
    main()
