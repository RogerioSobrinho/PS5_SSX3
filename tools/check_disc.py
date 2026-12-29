"""Read-only check for the original Xbox PAL revision used by this port."""
import argparse
import hashlib
import json
from pathlib import Path
import zlib

PAL_SHA256 = "2ddde69cdeceacb1ac9f52e0ab55f5df75c626c477dc23caaab137fc4679321b"


def check(root):
    xbe = root / "default.xbe"
    if not xbe.is_file() or xbe.is_symlink():
        raise ValueError("An extracted disc with default.xbe is required.")
    if xbe.stat().st_size != 3428352 or hashlib.sha256(xbe.read_bytes()).hexdigest() != PAL_SHA256:
        raise ValueError("Unsupported executable. Use the original European Xbox revision.")
    data = root / "data"
    if data.is_symlink() or not data.is_dir():
        raise ValueError("Missing data directory.")
    config = Path(__file__).resolve().parents[1] / "store/setup.example.json"
    slot = json.loads(config.read_text(encoding="utf-8"))["setup"]["slots"][0]
    for item in slot["files"]:
        name = item["path"]
        path = root / name
        if (not path.resolve().is_relative_to(root.resolve()) or path.parent.is_symlink()
                or path.is_symlink() or not path.is_file() or path.stat().st_size != item["size"]):
            raise ValueError(f"Missing or invalid {name}.")
        crc = 0
        with path.open("rb") as stream:
            while chunk := stream.read(1024 * 1024):
                crc = zlib.crc32(chunk, crc)
        if f"{crc:08x}" != item["crc32"]:
            raise ValueError(f"Disc revision or checksum mismatch: {name}.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    try:
        check(args.folder)
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    print("PAL executable and all four setup checksums match.")
