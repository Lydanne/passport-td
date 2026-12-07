#!/usr/bin/env python3
"""Match a GitHub Release download to the independently verified firmware."""

import argparse
import hashlib
import json
from pathlib import Path
from urllib.parse import unquote, urlsplit


FIRMWARE = "FoloToy-AI-Passport-full.bin"
MAX_FIRMWARE_BYTES = 8 * 1024 * 1024


def verify(repo: str, tag: str, metadata: Path, asset: Path, reference: Path) -> dict:
    release = json.loads(metadata.read_text(encoding="utf-8"))
    if release.get("tag_name") != tag or release.get("draft") is not False or not release.get("published_at"):
        raise ValueError("Expected a published Release for the specified tag")

    matching = [item for item in release.get("assets", []) if item.get("name") == FIRMWARE]
    if len(matching) != 1 or matching[0].get("state") != "uploaded" or asset.name != FIRMWARE:
        raise ValueError(f"Expected one uploaded {FIRMWARE} asset and its matching download")
    remote_asset = matching[0]
    url = urlsplit(remote_asset["browser_download_url"])
    path_prefix, _, path_suffix = unquote(url.path).partition("/releases/download/")
    if (url.scheme != "https" or url.netloc.lower() != "github.com" or url.query or url.fragment
            or path_prefix.lower() != f"/{repo.lower()}" or path_suffix != f"{tag}/{FIRMWARE}"):
        raise ValueError("Release download URL does not match the requested GitHub repository and tag")

    if asset.samefile(reference):
        raise ValueError("Use the independently verified image as the reference")
    size = asset.stat().st_size
    if not 0 < size <= MAX_FIRMWARE_BYTES or size != remote_asset["size"] or size != reference.stat().st_size:
        raise ValueError("Firmware size differs from the Release asset or verified image")

    digest = hashlib.sha256(asset.read_bytes()).hexdigest()
    if digest != hashlib.sha256(reference.read_bytes()).hexdigest():
        raise ValueError("Release download differs from the verified image")
    server_digest = remote_asset.get("digest")
    if server_digest and server_digest != f"sha256:{digest}":
        raise ValueError("Release download SHA-256 differs from GitHub's asset digest")

    return {"tag": tag, "download_url": url.geturl(), "bytes": size, "sha256": digest}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", required=True, help="GitHub owner/repo")
    parser.add_argument("--tag", required=True, help="Expected Release tag")
    parser.add_argument("--metadata", required=True, type=Path, help="GitHub API Release JSON")
    parser.add_argument("--asset", required=True, type=Path, help="Downloaded Release firmware")
    parser.add_argument("--reference", required=True, type=Path, help="Verified Actions artifact or local archived image")
    args = parser.parse_args()
    try:
        verified = verify(args.repo, args.tag, args.metadata, args.asset, args.reference)
    except (OSError, ValueError, KeyError, AttributeError, TypeError) as error:
        parser.exit(1, f"Release verification failed. {error}\n")
    print(json.dumps(verified, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
