"""Review the Git index before publication. Run in the public source checkout."""
from pathlib import Path
import re
import struct
import subprocess

ROOT = Path(__file__).resolve().parents[1]
FILES = set("""
.gitignore .github/workflows/source.yml LICENSE README.md BUILD.md CREDITS.md LICENSING.md build-local.sh
examples/dualsense.ini examples/ps5.ini
licenses/DefJam-MIT.txt licenses/LGPL-2.1.txt
licenses/xboxrecomp-MIT.txt licenses/xboxrecomp-NOTICE.txt
patches/port.patch patches/toolkit.patch
ps5/assets/icon0.png ps5/assets/pic0.dds ps5/assets/sidebar.png
ps5/cmake/ps5-toolchain.cmake ps5/cmake/ps5.cmake ps5/include/ps5_quiet_fflush.h
ps5/src/apu_ps5.c ps5/src/ds_pcm.h ps5/src/ds_trigger.h ps5/src/dualsense_ps5.c
ps5/src/fb_present_ps5.c ps5/src/input_ps5.c ps5/src/ps5_libc_compat.c
ps5/src/ps5_setup.c ps5/src/vkr_ps5.c ps5/tests/dualsense_test.c ps5/tests/pcm_test.h
ps5/src/disc_install.c ps5/src/disc_menu.c ps5/tests/disc_test.c
ps5/tools/make_setup_ui.py licenses/DejaVu.txt
ps5/tools/gen_ps5_buttons.py ps5/tools/gen_vk_loader.py ps5/tools/make_code_bin.py ps5/tools/make_placeholder_art.py
ps5/tools/png_to_side_header.py ps5/tools/ps5_package.sh
store/setup.example.json tools/check_disc.py tools/check_source.py
""".split())

PNG_ART = {
    "ps5/assets/icon0.png": (512, 512, 2),
    "ps5/assets/sidebar.png": (512, 320, 6),
}
DDS_ART = ("ps5/assets/pic0.dds",)
TITLE_W, TITLE_H = 3840, 2160


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT)


def title_dds_header():
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000
    header = struct.pack("<4sIIIIIII", b"DDS ", 124, flags, TITLE_H, TITLE_W,
                         TITLE_W * TITLE_H, 1, 1)
    header += b"\0" * 44
    header += struct.pack("<II4sIIIII", 32, 0x4, b"DX10", 0, 0, 0, 0, 0)
    header += struct.pack("<IIIII", 0x1000, 0, 0, 0, 0)
    header += struct.pack("<IIIII", 98, 3, 0, 1, 1)
    return header


def check():
    seen = set()
    for entry in git("ls-files", "--stage", "-z").split(b"\0"):
        if not entry:
            continue
        meta, raw = entry.split(b"\t", 1)
        mode, oid, stage = meta.split()
        name = raw.decode("utf-8")
        if name not in FILES or mode not in (b"100644", b"100755") or stage != b"0":
            raise ValueError(f"Unreviewed path, mode or stage: {name}")
        if name in PNG_ART:
            if mode != b"100644":
                raise ValueError(f"Unexpected mode for art: {name}")
            blob = git("cat-file", "blob", oid)
            width, height, color_type = PNG_ART[name]
            if len(blob) > 128 * 1024 or blob[:8] != b"\x89PNG\r\n\x1a\n" \
                    or struct.unpack(">II", blob[16:24]) != (width, height) \
                    or blob[24:26] != bytes((8, color_type)):
                raise ValueError(f"Unexpected placeholder PNG: {name}")
            seen.add(name)
            continue
        if name in DDS_ART:
            if mode != b"100644":
                raise ValueError(f"Unexpected mode for art: {name}")
            blob = git("cat-file", "blob", oid)
            if len(blob) != 148 + TITLE_W * TITLE_H or blob[:148] != title_dds_header():
                raise ValueError(f"Unexpected PS5 title DDS: {name}")
            seen.add(name)
            continue
        if int(git("cat-file", "-s", oid)) > 128 * 1024:
            raise ValueError(f"Unexpected file size: {name}")
        text = git("cat-file", "blob", oid).decode("utf-8")
        if "\0" in text or text.startswith("version https://git-lfs.") or any(
            len(line) > 1024 for line in text.splitlines()
        ):
            raise ValueError(f"Binary, LFS or unusually long line: {name}")
        if re.search(r"(?m)^(?:GIT binary patch|Binary files |-----BEGIN .*PRIVATE KEY|loc_[0-9A-F]{8}:)", text):
            raise ValueError(f"Review potential private material: {name}")
        if name.endswith(".patch"):
            for line in text.splitlines():
                if line.startswith(("+++ ", "--- ")) and not re.fullmatch(
                    r"(?:\+\+\+ b|--- a)/(?:CMakeLists\.txt|src/(?!recomp/)[\w/]+(?:\.[ch]|\.txt))", line
                ):
                    raise ValueError(f"Unexpected patch target: {line}")
        seen.add(name)
    if seen != FILES:
        raise ValueError(f"Missing reviewed files: {sorted(FILES - seen)}")
    print(f"Checked {len(seen)} indexed source files. Review changes manually before publishing.")


if __name__ == "__main__":
    check()
