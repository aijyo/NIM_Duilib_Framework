"""Install the pinned minimal Windows CEF SDK into the repository build cache."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from urllib.parse import quote
from urllib.request import urlopen

VERSION = "158.0.6+g23f1736+chromium-158.0.8127.89"
PACKAGES = {
    "x64": ("windows64", "1da0b9fe0e915bd41448939f944003d848f8d9e4d15c7d85d7a17cce656b1a9a"),
    "Win32": ("windows32", "48d4fbac2a63911f134c113298cb8b4e900f5577feb2f00504e75e4bcbea7e2e"),
}
CACHE = Path(__file__).resolve().parents[1] / "tmp" / "cef-sdk"


def fetch(architecture, destination, archive):
    platform, checksum = PACKAGES[architecture]
    filename = f"cef_binary_{VERSION}_{platform}_minimal.tar.bz2"
    marker = destination / ".nim-cef-sdk"
    if destination.exists():
        if marker.is_file() and marker.read_text().strip() == checksum and (
            destination / "Release" / "libcef.dll"
        ).is_file():
            return
        raise ValueError(f"{destination} already exists. Select an empty install location.")

    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as temp:
        staging = Path(temp)
        if archive is None:
            archive = staging / filename
            url = "https://cef-builds.spotifycdn.com/" + quote(filename)
            with urlopen(url, timeout=120) as source, archive.open("wb") as output:
                shutil.copyfileobj(source, output)
        digest = hashlib.sha256()
        with archive.open("rb") as source:
            for chunk in iter(lambda: source.read(1024 * 1024), b""):
                digest.update(chunk)
        if digest.hexdigest() != checksum:
            raise ValueError(f"SHA-256 mismatch for {archive}")
        sdk = staging / "sdk"
        sdk.mkdir()
        subprocess.run(["tar", "-xf", str(archive.resolve()), "--strip-components=1",
                        "-C", str(sdk)], check=True)
        if not (sdk / "Release" / "bootstrap.exe").is_file():
            raise ValueError("The verified archive did not produce a Windows SDK")
        (sdk / marker.name).write_text(checksum + "\n", encoding="ascii")
        sdk.rename(destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("architecture", choices=PACKAGES)
    parser.add_argument("--dest", type=Path, help="install directory (default tmp/cef-sdk/<architecture>)")
    parser.add_argument("--archive", type=Path, help="verify and install a previously downloaded archive")
    args = parser.parse_args()
    dest = args.dest or CACHE / args.architecture
    try:
        fetch(args.architecture, dest, args.archive)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
    print(f"CEF {VERSION} [{args.architecture}] {dest}")


if __name__ == "__main__":
    main()
