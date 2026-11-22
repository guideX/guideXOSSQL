# NDB1R4P11R3BL SQL Edge32 Index Capability

**Outcome: A — Edge32 hosted verified.** Persisted `IX_Rows_Edge32` is exposed as the fifth available production index, with signed Int32 point lookup through the production read-only provider and Native ELF API. Independent raw-page evidence and the hosted qualification suites passed. The existing SQL ABI and the four previously accepted indexes are preserved.

## Repositories and preserved work

| Repository | Checkout / branch | Starting HEAD | R3BL implementation HEAD |
| --- | --- | --- | --- |
| SQL | `D:\dev\guideXOS_SqlDatabase` / `main` | `9aad00147d4f550cda5faec0a48dc99c49ede531` | `8faa2cbdef2b89b76175ad94d6ce02cca9321022` |
| Server integration | `D:\dev\guideXOSServer_SQL_READ_RC_NDB1R4P11RAH` / `codex/ndb1r4p11rah-sql-read-integration` | `266796a0db58f0d7ca120d68513b54d5ebef79e1` | `e9f45aecc7c11f92d666c221f1cd7c3ab24e6556` |

The Edge64 work remains separate. The dedicated SQL Edge64 worktree is on `codex/ndb1r4p11r3bk-edge64` at `4acdd2f8b14cb1cb842b7e8f235bbe0d390b7d6f`; its Server worktree is on the same branch at `9672531a7e46dd61adc354968a41de8bdb9eab21`. Neither worktree was modified or staged. R3BL exposes identity 6 only; identity 5 remains unavailable, and this report does not claim Edge64 acceptance.

The R3BL commits contain only Edge32 capability work. No reset, clean, stash, rebase, branch switch, or push was used. Existing build-output and Python-cache files in the integration checkout were left untouched.

## Persisted Edge32 inventory

The verifier read the frozen `tests/fixtures/NDB1R4P11R3AH/multilevel.gxdb` directly. Its bytes and manifest were unchanged:

- Fixture SHA-256: `cf100504a5cbe5eaeebaa483d3b9265e3042860cb8363e383819f5d1e88d3c57`.
- Manifest SHA-256: `43687cbd0087e3ff8747605a1f3510dd4ee3eff780fe8a7e1ef5b45e7f90a8d3`.
- Catalog entry: `IX_Rows_Edge32`, identity 6, signed Int32, root page 259, owner 6.
- Structure: 38 internal pages, 66 leaves, and three root-to-leaf edges.
- Contents: 80 distinct keys: `INT32_MIN`, the actual integers `-38` through `39`, and `INT32_MAX`. Zero is present.
- Internal separators: 65 distinct values, `-38` through `26`.

The independent verifier checks catalog identity/type/root/owner, page CRCs, internal-node structure, signed ordering, the complete leaf chain, duplicate absence, all 80 key-to-locator associations, and both signed extrema. It uses raw persisted pages and does not call the production query service or key codec to derive expected answers.

Selected independently decoded results:

| Key | Persisted page:slot | Leaf page |
| ---: | ---: | ---: |
| `INT32_MIN` (`-2147483648`) | `3:0` | 9 |
| `-38` | `3:2` | 20 |
| `-1` | `130:7` | 284 |
| `0` | `190:0` | 293 |
| `1` | `190:1` | 299 |
| `39` | `479:0` | 489 |
| `INT32_MAX` (`2147483647`) | `3:1` | 489 |

The complete inventory, including every leaf page and locator, is `E:\CodexArtifacts\NDB1R4P11R3BL\raw-persisted-edge32-verification-final.json` (SHA-256 `a4524f85985d08103160c81fb2310187f8a5c5ac88dc9d953a0ff3a8ccd82f93`). The first valid nonmatch used by the lookup checks is `-2147483647`, selected from the verified key set.

## Production service and catalog

The service exposes the five accepted identities in catalog order: K64 (1), K32 (2), KBool (3), KText (4), and Edge32 (6). Identity 5 is not in the supported metadata list. The Edge32 entry reports signed Int32, point-only capability, and signed ascending/NULL-first comparison semantics.

Edge32 uses the existing portable Int32 encoder, bounded multilevel B-tree descent, trusted catalog metadata, and production read-only VFS page provider. Root/owner validation, page bounds, CRC checking, read-only enforcement, bounded result staging, cleanup, and no-partial-publication behavior remain in the existing service path. No Edge32-specific tree implementation, write operation, or dynamic allocation was introduced. The existing collector remains capped at 73 staged locators.

Catalog pagination retains its two-entry capacity. The three pages are `{1, 2}`, `{3, 4}`, and `{6}`, with continuation offsets `2`, `4`, and terminal offset `5`. Both the public API test and SDK demo discover Edge32 from returned catalog metadata and use the returned identity; neither supplies root page 259.

The Native ELF demo exercises every one of the 80 verified keys, both signed extrema, zero, negative/positive values, all internal separators, the `-1` to `0` boundary, a valid nonmatch, wrong key type, malformed Int32 representation, unsupported range, hidden identity 5, and a valid lookup after rejections. Existing K64, K32, Boolean, and binary-safe Text demonstrations remain in the same runner and passed.

## ABI, builds, and hosted qualification

No callback or structure layout changed. The ABI layout runner passed with the 288-byte legacy host-table prefix, 296-byte full callback table, callback offsets 256/264/272/280/288, 16-byte `gx_sql_key`, and 48-byte `gx_sql_range`.

| Qualification | Result | Evidence |
| --- | --- | --- |
| Independent raw-page verification | 80/80 persisted keys and complete locator map | JSON artifact above |
| Production SQL query-service/VFS runner | 115/115 | `native-sql-query-service-test.log` |
| Native ELF App Model/public API runner | 190 checks passed, 0 failed | `native-sql-application-api-test-final.log` |
| FAT32/VFS regression | 17/17 | `fat32-vfs-test.log` |
| ABI layout build and test | Pass | `native-abi-layout-test.log` |
| Fresh SQL Debug build and CTest | 35/35, 0 failed; 1,144.49 seconds | `sql-ctest.log` |
| Native ELF SDK sample build | Pass; staged manifest and ELF produced | `sdk-build.log` |
| Ordinary AMD64 kernel build | Pass; 21/21 baseline undefined symbols, no SQL service symbols | `kernel-ordinary-build.log` |
| Qualification AMD64 kernel build | Pass; provider and catalog APIs linked, 21/21 baseline undefined symbols | `kernel-qualification-build.log` |

The SDK artifact is `E:\CodexArtifacts\NDB1R4P11R3BL\sdk-apps\SQLReadDemo`. Its `app.json` stages `bin/amd64/sqlread.elf` with entry point `gx_main` and `database.read` permission. `nm -u` found no undefined SDK symbols; `gx_main` is the ELF entry at `0x2030d0`.

The ordinary and qualification kernel ELF files both retain the same 21 unique undefined-symbol set as the recorded R3BK baseline. Both PE images have zero imports. The ordinary ELF has no Native SQL service symbols; the qualification ELF links `gxNativeSqlExecuteRead`, catalog validation/enumeration, and the production page-provider entry points. Full symbol inventories are retained in `kernel-ordinary-undefined.txt`, `kernel-qualification-undefined.txt`, `kernel-provider-link-symbols.txt`, and `kernel-import-comparison.log`.

## Frozen image and guest status

The frozen R3BE ISO was not rebuilt or changed. Its verified SHA-256 remains `10d4a361c612c496ac2f39cb2cc9f272cd61d7166920c7458ad2bb6e8982e197` at `E:\CodexArtifacts\NDB1R4P11R3BE\candidate-final\guideXOS-NDB1R4P11R3BE-amd64.iso`.

No QAC admission or QEMU run was used. R3BH-R3 Native ELF application-lifecycle guest acceptance remains pending, and R3BB Gate 9 remains `UNVERIFIED`. Hosted execution is not guest evidence. Native ELF applications still execute in kernel address space; this work makes no application memory-isolation claim.

## Artifacts and next step

All R3BL logs, binaries, symbol inventories, and the independent oracle are under `E:\CodexArtifacts\NDB1R4P11R3BL`. The SQL Debug build is isolated at `sql-debug`; ordinary and qualification kernel outputs are isolated under `kernel-ordinary` and `kernel-qualification`.

The unchanged R3BE ISO, SQL fixture, and fixture manifest hashes are recorded above. SHA-256 hashes for the principal outputs are:

- SQL CTest log: `0e196def176619c5344c654fe8e0d4823a82a5770d952109d907d8a0f6470ba6`.
- SDK `sqlread.elf`: `a75f28b8cadf576ce0044307f0d72e28c231c37574de6f4c8e58414fdb908c57`.
- Ordinary kernel ELF: `c25aeda1d0f21d78ec0c8153a973ed0b9148c1458ff9227a3554278cfb215eb5`.
- Qualification kernel ELF: `32189d9158ff0f49d1d5036440d7ad5eb11aa08bb0f99833ed031c204cb278fe`.

The next guest-facing step is to schedule R3BH-R3/R3BB acceptance when QAC-exclusive admission is available, without changing the frozen ISO. Edge64 remains a separate workstream and should retain its independent qualification path.

## R3BL implementation commits

- SQL: `8faa2cbdef2b89b76175ad94d6ce02cca9321022`.
- Server integration: `e9f45aecc7c11f92d666c221f1cd7c3ab24e6556`.
