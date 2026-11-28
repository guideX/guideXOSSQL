#!/usr/bin/env python3
"""Independently derive the complete Edge64 key/locator oracle from raw pages.

This companion to verify_r3ah_persisted_index.py reads the frozen R3AH image,
validates its manifest/header/catalog and Edge64 tree, and emits the 80 actual
signed keys with their persisted page:slot locators. It does not call the SQL
service, production key codec, or query implementation.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
import uuid
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import verify_r3ah_persisted_index as raw  # noqa: E402


def properties(path: Path) -> dict[str, str]:
    result: dict[str, str] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if "=" in line:
            key, value = line.split("=", 1)
            result[key] = value
    return result


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ValueError(message)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--fixture",
        type=Path,
        default=Path(__file__).parent / "fixtures/NDB1R4P11R3AH/multilevel.gxdb",
    )
    parser.add_argument(
        "--manifest",
        type=Path,
        default=Path(__file__).parent / "fixtures/NDB1R4P11R3AH/fixture.manifest",
    )
    args = parser.parse_args()

    image = args.fixture.read_bytes()
    manifest_bytes = args.manifest.read_bytes()
    manifest = properties(args.manifest)
    image_sha = hashlib.sha256(image).hexdigest()
    # Git normalizes this committed text manifest to LF; normalize checkout
    # CRLF so provenance stays identical across Windows and Unix worktrees.
    canonical_manifest_bytes = manifest_bytes.replace(b"\r\n", b"\n")
    manifest_sha = hashlib.sha256(canonical_manifest_bytes).hexdigest()
    verifier_path = Path(__file__).with_name("verify_r3ah_persisted_index.py")
    verifier_sha = hashlib.sha256(verifier_path.read_bytes()).hexdigest()
    repo_root = Path(__file__).resolve().parents[1]

    def repo_path(path: Path) -> str:
        try:
            return path.resolve().relative_to(repo_root).as_posix()
        except ValueError:
            return str(path.resolve())

    page_size = raw.u32(image, 12)
    page_count = raw.u64(image, 40)
    catalog_root = raw.u64(image, 48)
    header = bytearray(image[:128])
    stored_header_crc = raw.u32(header, 64)
    header[64:68] = b"\0\0\0\0"
    require(zlib.crc32(header) & 0xFFFFFFFF == stored_header_crc,
            "database header checksum mismatch")

    dbid = str(uuid.UUID(bytes=image[16:32]))
    creation_time = raw.u64(image, 32)
    require(args.fixture.name == manifest["image.1.file"],
            "fixture filename does not match the frozen manifest")
    require(len(image) == int(manifest["image.1.file_length"]),
            "fixture length does not match the frozen manifest")
    require(image_sha == manifest["image.1.sha256"],
            "fixture SHA-256 does not match the frozen manifest")
    require(dbid == manifest["image.1.database_id"],
            "database identity does not match the frozen manifest")
    require(raw.u16(image, 8) == int(manifest["image.1.format_major"]) and
            raw.u16(image, 10) == int(manifest["image.1.format_minor"]),
            "database format version does not match the frozen manifest")
    require(page_size == int(manifest["image.1.page_size"]) and
            page_count == int(manifest["image.1.page_count"]) and
            catalog_root == int(manifest["image.1.catalog_root_page_id"]),
            "database page geometry/catalog root does not match the manifest")
    require(creation_time == int(manifest["image.1.creation_time_unix_nanos"]),
            "database creation time does not match the frozen manifest")
    require(page_size == raw.PAGE_SIZE and len(image) == page_size * page_count,
            "database page geometry is inconsistent")

    tables, indexes, continuation_ids = raw.parse_catalog(
        image, page_size, page_count, catalog_root)
    require(len(tables) == 1 and tables[0]["id"] == 1 and
            tables[0]["name"] == "Rows" and tables[0]["rows"] == 80,
            "persisted table record differs from the approved fixture")
    edge = next((item for item in indexes if item["id"] == 5), None)
    require(edge is not None, "persisted Edge64 index record is absent")
    require(edge["name"] == manifest["image.1.index.4.name"] == "IX_Rows_Edge64" and
            edge["table_id"] == int(manifest["image.1.index.4.table_id"]) == 1 and
            edge["column_ordinal"] ==
                int(manifest["image.1.index.4.column_ordinal"]) == 5 and
            edge["root"] == int(manifest["image.1.index.4.root_page_id"]) == 218 and
            edge["entry_count"] ==
                int(manifest["image.1.index.4.entry_count"]) == 80,
            "persisted Edge64 record differs from the frozen package manifest")
    require(int(manifest["image.1.index.4.owner_index_id"]) == edge["id"],
            "trusted Edge64 owner differs from its persisted identity")
    column = next((column for column in tables[0]["columns"]
                   if column["ordinal"] == edge["column_ordinal"]), None)
    require(column is not None and column["name"] == "Edge64" and
            column["type"] == 3 and raw.TYPE_NAMES[column["type"]] == "Int64",
            "persisted Edge64 column is not signed Int64")
    require(not column["nullable"],
            "persisted Edge64 column is expected to be NOT NULL")

    tree = raw.index_tree(image, page_size, page_count, edge)
    require(tree["root_type"] == manifest["image.1.index.4.root_page_type"],
            "Edge64 root page type differs from the frozen package manifest")
    entries: list[dict[str, int | str]] = []
    leaf_ranges: list[dict[str, int | str]] = []
    for leaf_position, leaf_page in enumerate(tree["leaf_pages"]):
        payload, page_type, _ = raw.checked_page(
            image, leaf_page, page_size, raw.INDEX_LEAF)
        next_leaf, leaf_rows = raw.leaf_entries(payload, edge["id"])
        expected_next = (tree["leaf_pages"][leaf_position + 1]
                         if leaf_position + 1 < len(tree["leaf_pages"]) else 0)
        require(next_leaf == expected_next,
                f"leaf chain mismatch at page {leaf_page}")
        require(page_type == raw.INDEX_LEAF and leaf_rows,
                f"leaf page {leaf_page} is empty or has the wrong type")
        decoded = [int(raw.decode_key(encoded, column["type"]))
                   for encoded, _ in leaf_rows]
        leaf_ranges.append({
            "page_id": leaf_page,
            "entry_count": len(leaf_rows),
            "first_key": str(decoded[0]),
            "last_key": str(decoded[-1]),
        })
        for (encoded, (page_id, slot)), key in zip(leaf_rows, decoded):
            require(page_id < page_count,
                    f"locator page {page_id} exceeds database page count")
            entries.append({
                "key": str(key),
                "page_id": page_id,
                "slot": slot,
                "leaf_page": leaf_page,
            })

    keys = [int(entry["key"]) for entry in entries]
    require(len(entries) == edge["entry_count"] == 80,
            "observed Edge64 entry count differs from the persisted catalog")
    require(len(set(keys)) == len(keys) == 80,
            "Edge64 keys are not 80 distinct signed values")
    require(all(left < right for left, right in zip(keys, keys[1:])),
            "decoded Edge64 keys are not strictly signed-ascending")
    require(keys[0] == -(1 << 63) and keys[-1] == (1 << 63) - 1,
            "observed Edge64 endpoints do not match signed Int64 limits")
    require(any(key < 0 for key in keys) and any(key > 0 for key in keys) and
            0 in keys,
            "Edge64 does not include the required signed-side values and zero")

    gaps = [
        {"left_key": str(left), "right_key": str(right),
         "first_absent_key": str(left + 1)}
        for left, right in zip(keys, keys[1:]) if right - left > 1
    ]
    require(gaps, "no actual absent-key gap exists for no-match testing")
    boundary_missing = [keys[0] + 1, keys[-1] - 1]
    require(all(candidate not in set(keys) for candidate in boundary_missing),
            "representable values adjacent to the persisted endpoints are present")

    separators: set[int] = set()
    for page_id, _ in tree["internal_pages"]:
        payload, _, _ = raw.checked_page(
            image, page_id, page_size, raw.INDEX_INTERNAL)
        child_count = raw.u32(payload, 16)
        for position in range(child_count):
            slot_offset = page_size - raw.PAGE_HEADER_SIZE - (position + 1) * 8
            offset, length = raw.u32(payload, slot_offset), raw.u32(payload, slot_offset + 4)
            record = payload[offset:offset + length]
            separator_length = raw.u32(record, 8)
            separator = record[12:12 + separator_length]
            if position == 0 and separator_length == 0:
                continue
            require(len(separator) == separator_length and separator_length >= 12,
                    f"malformed physical separator on internal page {page_id}")
            logical_key = separator[:-12]
            separators.add(int(raw.decode_key(logical_key, column["type"])))

    expected_manifest_tree = {
        "root_page": int(manifest["image.1.index.4.root_page_id"]),
        "owner_index_id": int(manifest["image.1.index.4.owner_index_id"]),
        "root_page_type": manifest["image.1.index.4.root_page_type"],
        "recorded_entries": int(manifest["image.1.index.4.entry_count"]),
    }
    output = {
        "provenance": {
            "fixture": repo_path(args.fixture),
            "fixture_sha256": image_sha,
            "fixture_manifest": repo_path(args.manifest),
            "fixture_manifest_sha256": manifest_sha,
            "raw_page_verifier": repo_path(verifier_path),
            "raw_page_verifier_sha256": verifier_sha,
            "oracle_verifier": repo_path(Path(__file__)),
            "oracle_verifier_sha256": hashlib.sha256(
                Path(__file__).read_bytes()).hexdigest(),
        },
        "database": {
            "identity": dbid,
            "format_major": raw.u16(image, 8),
            "format_minor": raw.u16(image, 10),
            "creation_time_unix_nanos": creation_time,
            "bytes": len(image),
            "page_size": page_size,
            "page_count": page_count,
            "catalog_root_page": catalog_root,
            "catalog_version": 3,
            "catalog_continuation_pages": continuation_ids,
        },
        "index": {
            "identity": edge["id"],
            "name": edge["name"],
            "table": tables[0]["name"],
            "column": column["name"],
            "key_type": "signed Int64",
            "nullable": column["nullable"],
            "null_ordering": "not applicable; persisted column is NOT NULL",
            **expected_manifest_tree,
        },
        "tree": {
            "internal_page_count": len(tree["internal_pages"]),
            "leaf_page_count": len(tree["leaf_pages"]),
            "maximum_descent_edges": tree["depth"],
            "distinct_key_count": len(set(keys)),
            "minimum_key": str(keys[0]),
            "maximum_key": str(keys[-1]),
            "contains_zero": 0 in keys,
            "negative_to_nonnegative": next(
                {"negative_key": str(left), "nonnegative_key": str(right)}
                for left, right in zip(keys, keys[1:]) if left < 0 <= right),
            "internal_separator_keys": [str(key) for key in sorted(separators)],
            "leaf_ranges": leaf_ranges,
            "actual_gaps": gaps,
            "absent_values_adjacent_to_endpoints": [
                str(key) for key in boundary_missing],
        },
        "entries": entries,
    }
    print(json.dumps(output, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
