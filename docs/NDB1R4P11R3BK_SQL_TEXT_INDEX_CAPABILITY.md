# NDB1R4P11R3BK SQL Text Index Capability

**Outcome:** `BINARY_SAFE_TEXT_POINT_LOOKUP_HOSTED_VERIFIED`

R3BK adds the fourth production SQL catalog entry, `IX_Rows_KText`, and supports read-only point lookup for its persisted binary Text keys through the existing provider, FAT32/VFS, and Native ELF application interfaces. Hosted tests and freestanding builds passed. This report makes no guest-execution or application-memory-isolation claim.

## Repositories and preserved state

| Repository | Checkout | Starting branch / HEAD | Implementation commit |
| --- | --- | --- | --- |
| SQL | `D:\dev\guideXOS_SqlDatabase` | `main` / `910951aeafce8e9b636e9d6168e9e3e738a375b0` | `cec68215123e36aca2e25d175804916a82681ae3` |
| Server integration | `D:\dev\guideXOSServer_SQL_READ_RC_NDB1R4P11RAH` | `codex/ndb1r4p11rah-sql-read-integration` / `9cb9787e766694ab6ecc8e7b83003c6c18201c96` | `266796a0db58f0d7ca120d68513b54d5ebef79e1` |

The R3BJ report at `docs/NDB1R4P11R3BJ_SQL_INDEX_CAPABILITY_EXPANSION.md` identified the Server integration checkout and the correct starting revision. At preflight, the SQL tracked tree was clean and only Python cache directories were untracked; the Server integration checkout had pre-existing untracked build output and cache trees. Those outputs were preserved. No reset, clean, stash, rebase, branch switch, or push was used.

Additional Edge64 oracle files and overlapping worktree-only Edge64 service edits appeared during this run. They were kept out of the two implementation commits and left in place. R3BK exposes only K64, K32, KBool, and KText. Edge64 and Edge32 are not catalog entries and are not query targets in the committed R3BK service.

The frozen R3BE ISO was not rebuilt or modified. Its SHA-256 remains `10d4a361c612c496ac2f39cb2cc9f272cd61d7166920c7458ad2bb6e8982e197` at `E:\CodexArtifacts\NDB1R4P11R3BE\candidate-final\guideXOS-NDB1R4P11R3BE-amd64.iso`.

## Text key ABI assessment

The existing `gx_sql_key` is 16 bytes: an 8-byte tag/null prefix and an 8-byte value union. A Text payload now uses that existing union as a one-byte explicit length followed by seven inline bytes. The key carries no guest pointer and the structure size and value offset remain unchanged. `gx_sql_range` remains 48 bytes.

The inline representation safely covers the persisted three-byte `61 00 62` and five-byte `6f 74 68 65 72` keys, including the embedded zero. It supports Text payloads up to seven bytes; it does not claim to represent arbitrary longer Text values. `is_null` distinguishes NULL from a non-NULL empty byte string, and a NULL key must have length zero.

The production codec represents NULL as `{00}` and a non-NULL value as `{01}` followed by exactly the supplied bytes. The request bound is eight encoded bytes. Text ordering is unsigned bytewise lexicographic ordering, then length, with NULL first. Key identity and comparison use explicit lengths; they do not use `strlen`, `strcmp`, terminators, collation, or Unicode normalization.

The established host callback layout did not change: SQL callbacks remain at offsets 256, 264, 272, and 280; catalog remains at 288; the legacy prefix remains 288 bytes and the full host table remains 296 bytes. The public key remains 16 bytes and the range remains 48 bytes. `native_abi_layout_test` passed against the updated headers.

## Persisted KText verification

The unchanged fixture is `tests/fixtures/NDB1R4P11R3AH/multilevel.gxdb`: 80 rows, 250,880 bytes, 512-byte pages, and 490 pages. Its SHA-256 is `cf100504a5cbe5eaeebaa483d3b9265e3042860cb8363e383819f5d1e88d3c57`.

The independent Python verifier reads raw pages and checks CRCs, catalog and index identity, page ownership, key type, root identity, internal-node key order, tree traversal against the leaf chain, duplicate locator ordering, complete expected page:slot sequences, and persisted byte lengths. It does not call the production query service or the portable Text codec to derive expected locators. The final JSON report is `E:\CodexArtifacts\NDB1R4P11R3BK\raw-persisted-index-verification-r3bk-final.json` (SHA-256 `ba1a39d442bf0a33d5d128b18c82b87da9c3d20b7838eb41022c38bad0197f1c`).

The verified KText index has identity 4, root page 375, owner 4, 22 internal pages, 45 leaves, and three root-to-leaf edges. It contains 80 entries in three groups:

| Encoded key | Stored value length | Count |
| --- | ---: | ---: |
| NULL: `00` | 0 | 8 |
| Bytes `61 00 62`: `01 61 00 62` | 3 | 24 |
| Bytes `6f 74 68 65 72`: `01 6f 74 68 65 72` | 5 | 48 |

Complete independently decoded locator sequences, in persisted duplicate order:

**NULL (8):** `3:0, 10:3, 22:6, 130:1, 190:4, 250:7, 360:3, 422:6`

**Bytes `61 00 62` (24):** `3:3, 3:6, 10:1, 10:4, 10:7, 22:2, 22:5, 71:0, 71:3, 71:6, 130:4, 130:7, 190:2, 190:5, 250:0, 250:3, 250:6, 308:1, 308:4, 360:0, 360:6, 422:1, 422:4, 422:7`

**Bytes `6f 74 68 65 72` (48):** `3:1, 3:2, 3:4, 3:5, 3:7, 10:0, 10:2, 10:5, 10:6, 22:0, 22:1, 22:3, 22:4, 22:7, 71:1, 71:2, 71:4, 71:5, 71:7, 130:0, 130:2, 130:3, 130:5, 130:6, 190:0, 190:1, 190:3, 190:6, 190:7, 250:1, 250:2, 250:4, 250:5, 308:0, 308:2, 308:3, 308:5, 308:6, 360:1, 360:2, 360:4, 360:5, 360:7, 422:0, 422:2, 422:3, 422:5, 479:0`

The verifier and final fixture hash are retained under `E:\CodexArtifacts\NDB1R4P11R3BK`.

## Production service and catalog

The trusted production catalog now contains four identities in stable order: K64 point lookup, K32 bounded range scan, KBool point lookup, and KText point lookup. It returns at most two entries per response, with continuation offsets advancing by the returned count. The Server API test verifies pages `{K64, K32}` and `{KBool, KText}` and the one-entry final offset.

The production SQL read service validates the Text tagged encoding and fixed eight-byte maximum, resolves identity 4 only through trusted metadata, and routes the request through the existing multilevel lookup and read-only page provider. Root and owner checks, page bounds, CRC checks, staged result publication, capacity handling, VFS cleanup, and recovery behavior remain in force. The query path performs no writes and uses no unbounded allocation. KText range scans remain unsupported.

Catalog metadata reports point-only capability, Text key type, bytewise ascending/NULL-first semantics, and the existing 73-result maximum. The SDK demo discovers KText by its returned catalog name and metadata, then uses the returned identity and type; it does not supply a root page.

## Native ELF demonstration

The updated `SQLReadDemo` retains the K64, K32, and Boolean demonstrations and adds Text cases for NULL (8 locators), embedded-NUL bytes (24), and `other` (48). It also checks no match, wrong key type, length 8 rejection, capacity 47 failure without partial publication, unsupported Text range, and a successful lookup after rejected requests. Expected locator arrays are checked independently against the raw-page output.

The hosted Native ELF App Model/public API runner passed. It executes the SDK entry point through the production callbacks and SQL/VFS integration, verifies two-entry catalog pagination and Text metadata, and preserves the earlier index behavior. The runner log is `E:\CodexArtifacts\NDB1R4P11R3BK\native-sql-application-api-test-final2.log`.

## Hosted qualification

- Independent raw-page verification passed for all six persisted indexes and recorded the three complete KText locator groups above.
- Production SQL query-service and VFS integration passed **91/91** checks, including the three Text groups, embedded zero preservation, malformed encoding rejection, insufficient capacity without partial results, unsupported range rejection, recovery, file-handle cleanup, and fixture/image immutability. Log: `E:\CodexArtifacts\NDB1R4P11R3BK\native-sql-query-service-test-final.log`.
- Hosted Native ELF application API runner passed, including the SDK demo and catalog pagination checks. Log: `E:\CodexArtifacts\NDB1R4P11R3BK\native-sql-application-api-test-final2.log`.
- FAT32/VFS regressions passed **17/17**. Log: `E:\CodexArtifacts\NDB1R4P11R3BK\fat32-vfs-test.log`.
- Native ABI layout test passed. Log: `E:\CodexArtifacts\NDB1R4P11R3BK\native-abi-layout-test.log`.
- Fresh SQL Debug configure and full build passed. The fresh CTest run passed **35/35** tests with zero failures in **1,028.23 seconds**. Configure, build, and CTest logs are in `E:\CodexArtifacts\NDB1R4P11R3BK\sql-debug-configure.log`, `...\sql-debug-build.log`, and `...\sql-debug-ctest.log`.

## Freestanding builds, imports, and bounded storage

The ordinary and qualification AMD64 kernels both built from the Server integration checkout. Their final ELFs and PEs are retained under `E:\CodexArtifacts\NDB1R4P11R3BK\kernel-ordinary` and `...\kernel-qualification`.

The Native ELF SDK example built successfully. It is a 21,880-byte ELF64 x86-64 executable with entry point `0x202620`; `llvm-nm -u` reports no undefined or import symbols. Its SHA-256 is `6a8141eeb8d266a30c204b62edd62624ac2b4823f7f37ad49245589ca855cc70`.

Both final kernels have exactly the same 21 undefined/import symbols as the R3BJ baseline; comparison found zero additions or removals. The production kernel links `gxNativeSqlExecuteRead`, `gxNativeSqlIndexPageProviderOpen`, and the public `hostLookupIndex` callback. The baseline comparison files and provider symbol evidence are in the R3BK artifact folder.

The freestanding `-fstack-usage` compile reports a 3,128-byte static frame for `gx_main` in `sdk-stack\main.su`. Text query storage is explicitly bounded: seven inline bytes in the public key, at most eight tagged bytes at the service boundary, and no more than 73 staged result locators. The 80 expected Text locators in the demo are static read-only data. This measurement is the entry function's reported frame, not a claim about total runtime stack across the call graph.

Final artifact hashes:

| Artifact | SHA-256 |
| --- | --- |
| Ordinary kernel ELF | `d2f3f1133bb0377a1c898e425659fc8f561ff49154fdb603b70944e1682e5dcf` |
| Ordinary kernel PE | `0b192063f5a4b67a4f2d629a361c33b6c89bb7f3ed554fbafae84522aa2fcde4` |
| Qualification kernel ELF | `af36fdcaf24da22fcc3158c8afeee64bc8ae11a20a51bd92ff8ea917558aa051` |
| Qualification kernel PE | `cbe3edfa3d4ad9277305e17d97c7eb4456675ff685c8e64cb3791638f96be479` |
| SQLReadDemo ELF | `6a8141eeb8d266a30c204b62edd62624ac2b4823f7f37ad49245589ca855cc70` |
| Fresh SQL Debug CTest log | `d61272d90f083fe03080b7c7801a4fb2adb0c83baf576cf217a2f1c741352d0c` |

No app manifest, fixture, ramdisk, firmware ISO, or guest image was rewritten for these builds. The SDK ELF and kernel outputs were written to the R3BK artifact folder; qualification artifacts and test logs are retained under `E:\CodexArtifacts\NDB1R4P11R3BK`.

## Guest boundary and next capability

No QAC admission or QEMU run occurred. R3BH-R3 application-lifecycle guest acceptance remains pending, and R3BB Gate 9 remains `UNVERIFIED`. Hosted Native ELF execution is not guest evidence. Native ELF applications continue to execute in kernel address space under the existing architecture.

A suitable next SQL milestone is a separately qualified Edge64 point-query capability, including its signed endpoint keys and independent locator oracle. Edge64 and Edge32 remain unexposed in R3BK.

## Final revisions

Implementation commits: SQL `cec68215123e36aca2e25d175804916a82681ae3`; Server integration `266796a0db58f0d7ca120d68513b54d5ebef79e1`. This report is committed in the subsequent SQL documentation commit.
