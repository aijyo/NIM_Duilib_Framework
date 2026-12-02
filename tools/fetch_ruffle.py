"""Deploy the pinned Ruffle web player and its license notices beside the executable."""
import argparse
import hashlib
from pathlib import Path
import shutil
import sys
import tempfile
from urllib.request import urlopen
from zipfile import BadZipFile, ZipFile

ROOT = Path(__file__).resolve().parents[1]
VERSION = "0.8.0"
ARCHIVE = f"ruffle-{VERSION}-web-selfhosted.zip"
ARCHIVE_URL = f"https://github.com/ruffle-rs/ruffle/releases/download/v{VERSION}/{ARCHIVE}"
ARCHIVE_SHA256 = "9c08a0220a79dbe410435499d576d7ce6d0f146b4691ceb1e4e4d46ed2cf0bc4"
NOTICES = f"ruffle-{VERSION}-web-LICENSE.md"
NOTICES_URL = f"https://raw.githubusercontent.com/ruffle-rs/ruffle/v{VERSION}/web/LICENSE.md"

# Hashes of the upstream distribution, also used to verify an existing offline install.
FILES = {
    "LICENSE_APACHE": "62c7a1e35f56406896d7aa7ca52d0cc0d272ac022b5d2796e7d6905db8a3636a",
    "LICENSE_MIT": "4de9338a7879c68e911742a7d691f0797ff1ef8d8a6fb978b0c711e258fe959c",
    "README.md": "cdbeefd04e27a2fe80f735210fa4c054e376802eb43a16d9b6eeae78500f2bde",
    "package.json": "79c2054a33ff53361caa32042d575d625ede79234c33ee095cdad529bd8ab80a",
    "ruffle.js": "3abfdeee9373e3ad654973d31cbb255d75dfdcbf44124d5d9882f026d99bc8b7",
    "ruffle.js.map": "f8b42617ccfc181682348f817044834b718f1778a01883b94a304cfb688a6ea9",
    "ruffle_web-wasm_mvp_bg.UMWKJ7EM.wasm": "070f9859d2ebe421388cc437ccf950fe98c344850ba91faf340730a00e14df44",
    "ruffle_web_bg.QDRSAAAZ.wasm": "ab23c8d226603425f4f4b620aa035c64df46dba9e8149e7e33ef54e0a25547cb",
    "THIRD_PARTY_NOTICES.md": "83e0a3ea1690281ca2c70f92c17dff9a05f110c0100242478a89bb0a06e815a3",
}


def verify(path, checksum):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    if digest.hexdigest() != checksum:
        raise ValueError(f"SHA-256 mismatch: {path}")


def cached_file(path, url, checksum, offline):
    if path.is_file():
        verify(path, checksum)
    else:
        if offline:
            raise FileNotFoundError(f"Offline cache is missing {path}")
        path.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=path.parent) as staging:
            downloaded = Path(staging) / path.name
            with urlopen(url, timeout=120) as source, downloaded.open("wb") as output:
                shutil.copyfileobj(source, output)
            verify(downloaded, checksum)
            downloaded.replace(path)
    return path


def verify_install(destination):
    for name, checksum in FILES.items():
        verify(destination / name, checksum)


def install(destination, cache, offline):
    if destination.exists() and any(destination.iterdir()):
        verify_install(destination)
        return
    archive = cached_file(cache / ARCHIVE, ARCHIVE_URL, ARCHIVE_SHA256, offline)
    notices = cached_file(cache / NOTICES, NOTICES_URL, FILES["THIRD_PARTY_NOTICES.md"], offline)
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as staging:
        tree = Path(staging) / "ruffle"
        tree.mkdir()
        with ZipFile(archive) as distribution:
            distribution.extractall(tree)
        shutil.copyfile(notices, tree / "THIRD_PARTY_NOTICES.md")
        verify_install(tree)
        if destination.is_dir() and not any(destination.iterdir()):
            destination.rmdir()
        try:
            tree.rename(destination)
        except FileExistsError:
            verify_install(destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dest", type=Path, default=ROOT / "bin" / "ruffle",
                        help="runtime directory (default: bin/ruffle)")
    parser.add_argument("--cache", type=Path, default=ROOT / "tmp" / "ruffle-archives",
                        help="directory for the official ZIP and license notice")
    parser.add_argument("--offline", action="store_true", help="use local files only")
    args = parser.parse_args()
    try:
        install(args.dest, args.cache, args.offline)
    except (OSError, ValueError, BadZipFile) as error:
        sys.exit(str(error))
    print(f"Ruffle {VERSION} verified in {args.dest}")


if __name__ == "__main__":
    main()
