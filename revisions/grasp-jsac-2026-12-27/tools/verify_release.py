"""Verify the published release manifest and original frozen-artifact hashes."""

import hashlib
import json
from pathlib import Path


def verify(base, entries):
    failures = []
    for name, expected in entries.items():
        path = base / name
        if not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != expected:
            failures.append(name)
    return failures


def main():
    release = Path(__file__).resolve().parents[1]
    manifest = json.loads((release / "MANIFEST.json").read_text())
    frozen = release / "frozen-artifact"
    frozen_manifest = json.loads((frozen / "SHA256.json").read_text())
    failures = verify(release, manifest["sha256"])
    failures += ["frozen-artifact/" + p for p in verify(frozen, frozen_manifest)]
    if failures:
        raise SystemExit("Hash verification failed:\n" + "\n".join(failures))
    print(f"Verified {len(manifest['sha256'])} release files.")
    print(f"Verified all {len(frozen_manifest)} original frozen-artifact entries.")


if __name__ == "__main__":
    main()
