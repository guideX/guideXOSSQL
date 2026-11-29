# NDB1R4P11R3BM Six-Index Read-Only SQL Integration

## Outcome

The integrated SQL and Server source changes are committed on isolated R3BM branches. Hosted qualification passed for the persisted-index oracle, production SQL service, FAT32/VFS path, App Model API and lifecycle, SDK ABI, native-link compatibility, and the full committed-source Debug CTest inventory: 39/39 tests passed in 1005.42 seconds. The final run log is `E:/CodexArtifacts/NDB1R4P11R3BM/sql-ctest-committed.log`.

This phase does not claim guest execution. QEMU and QAC were not used.

## Branches and source provenance

| Repository | Starting point | Isolated R3BM branch |
|---|---|---|
| SQL Database | main, fb6c01e4de54db1fd6a28cc69ab1f76f271cb080 | C:/Users/guideX/.codex/worktrees/r3bm-sql-six-index/guideXOS_SqlDatabase, codex/r3bm-six-index-integration |
| Server | codex/ndb1r4p11rah-sql-read-integration, e9f45aecc7c11f92d666c221f1cd7c3ab24e6556 | C:/Users/guideX/.codex/worktrees/r3bm-server-six-index/guideXOSServer, codex/r3bm-six-index-integration |

The existing SQL main supplies the K64, K32, Boolean, binary-safe Text, and Edge32 implementations. The Text implementation originates at cec68215123e36aca2e25d175804916a82681ae3; Edge32 originates at 8faa2cbdef2b89b76175ad94d6ce02cca9321022. The existing Server integration supplies the Native ELF host API, bounded catalog pagination, application ownership/session rules, and the App Model service boundary.

Edge64 provenance was verified in the object database: SQL implementation 977cf778d910c4dcb6c9f96187dea2fcf102a07c, SQL qualification report 4acdd2f8b14cb1cb842b7e8f235bbe0d390b7d6f, and Server implementation 9672531a7e46dd61adc354968a41de8bdb9eab21. The R3BL comparison report is 2e69094590b25dc61472c5bd197e22fee525057d. R3BM adapted the accepted Edge64 source into the newer Text/Edge32 baseline; it did not cherry-pick an entire older branch.

## Compatibility matrix and integration decisions

| Area | Existing Text/Edge32 baseline | Edge64 reference | R3BM resolution |
|---|---|---|---|
| SQL catalog | IDs 1–4 and 6; Edge32 remains identity 6 | Edge64 uses identity 5 | Inserted Edge64 before Edge32 in the single catalog; persisted ID-to-root/owner mapping is preserved. |
| Key metadata | Signed nullable integers, Boolean, and length-delimited Text | Signed Int64 with no NULL entries | Added one comparison semantic for signed ascending/no NULLs; all other metadata remains unchanged. |
| Dispatch | K64/KBool/KText point, K32 bounded range, Edge32 point | Edge64 point | Added Edge64 to the point dispatcher. Edge64 and Edge32 range requests explicitly return unsupported. |
| Native ELF ABI | Existing SQL host callbacks and structures | Adds public Edge64 identity and comparison value | Added enum values only. Callback signatures, API version, structure layout, optional catalog callback, session ownership, and cleanup remain unchanged. |
| SDK demo | Text and Edge32 checks already use the public host interface | Independent 80-key Edge64 oracle | Added Edge64 lookups and failure/recovery checks; kept the Text and Edge32 cases and two-entry catalog pagination. |
| Hosted fixture validator | Existing R3AH manifest parser rejected carriage returns | Same fixture content | Made the parser accept CRLF by stripping a final carriage return per line; fixture bytes and fields are unchanged. |

The Server catalog still exposes exactly one entry per persisted index in identity order. Each catalog page holds at most two entries, so applications discover IDs 1–6 at offsets 0, 2, and 4 without skips or duplicates. One production service and one catalog registry are used. Trusted package metadata supplies the approved names, roots, and owners; the production reader validates persisted catalog/root/owner relationships through the read-only VFS. This does not claim arbitrary persisted catalog parsing.

## Six-index catalog and supported operations

| ID | Index | Key type | Supported SQL operation | Root page | Owner | Entries |
|---:|---|---|---|---:|---:|---:|
| 1 | IX_Rows_K64 | Int64 | Point lookup | 234 | 1 | 80 |
| 2 | IX_Rows_K32 | Int32 | Bounded range scan | 148 | 2 | 80 |
| 3 | IX_Rows_KBool | Boolean | Point lookup | 124 | 3 | 80 |
| 4 | IX_Rows_KText | Text | Existing binary-safe point operations | 375 | 4 | 80 |
| 5 | IX_Rows_Edge64 | Int64 | Point lookup | 218 | 5 | 80 |
| 6 | IX_Rows_Edge32 | Int32 | Point lookup | 259 | 6 | 80 |

All results are ordered locators and retain the existing maximum of 73 rows per supported request. Edge64 uses signed ascending comparison without NULLs. K64, K32, Boolean, Text, and Edge32 retain their existing NULL ordering and key encodings. Range scanning remains limited to K32; Edge64, Edge32, and the other point-only indexes reject range operations without publishing partial output.

## Independent persisted-page oracles

The six-tree raw-page verification used the closed R3AH fixture directly, independently of production SQL results. The fixture SHA-256 is cf100504a5cbe5eaeebaa483d3b9265e3042860cb8363e383819f5d1e88d3c57; it is 250,880 bytes with 490 pages. All six catalogs reported 80 persisted entries and the roots/owners shown above. The JSON evidence is E:/CodexArtifacts/NDB1R4P11R3BM/raw-persisted-six-index-verification.json.

The accepted R3BK Edge64 oracle independently checked all 80 signed key/locator pairs, including INT64_MIN at 3:0 and INT64_MAX at 479:0. Hosted tests also check the absent probes INT64_MIN+1, 39, and INT64_MAX-1. The oracle output is E:/CodexArtifacts/NDB1R4P11R3BM/raw-persisted-edge64-oracle.json.

Other raw fixture groups include K64 NULL: 7 and key 7: 73; K32 four signed non-NULL groups plus 16 NULL entries; Boolean NULL/false/true groups of 12/34/34; and Text NULL/byte-key groups of 8/24/48. The Text byte keys are 61 00 62 (length 3) and 6f 74 68 65 72 (length 5). The SDK and hosted service preserve the embedded NUL by passing an explicit byte length.

Edge32 was independently verified with INT32_MIN, every value from −38 through 39, and INT32_MAX. Its absent probes include −2147483647 and 40. The Edge64 sequence was not reused for Edge32.

## Production service, App Model, and SDK

The production reader resolves metadata internally, validates key type and operation, associates the request with the caller-owned database session, reads genuine persisted pages through the read-only VFS provider, stages ordered locators, and publishes only after successful traversal and close. Rejected requests preserve caller output. Provider errors, corrupt roots, foreign owners, insufficient capacity, short reads, close failures, and recovery after rejection are covered.

The Native ELF demo discovers all six indexes through the public paginated catalog and executes K64 point, K32 range, Boolean NULL/false/true, binary-safe Text point, all 80 Edge64 points, and all 80 Edge32 points. It also checks signed extrema, absent probes, wrong key types, unsupported ranges, insufficient capacity, recovery after rejection, close, and closed-handle behavior. No result rows are synthesized in the demo.

ABI checks retain SQL callbacks at offsets 256, 264, 272, and 280 and catalog at 288; the legacy table prefix is 288 bytes, full host table 296 bytes, gx_sql_key 16 bytes, and gx_sql_range 48 bytes. The hosted ABI layout test passes. The built SDK ELF is ELF64 x86-64 with gx_main as its entry symbol and zero undefined symbols.

## Hosted qualification evidence

| Qualification | Result | Evidence under E:/CodexArtifacts/NDB1R4P11R3BM |
|---|---:|---|
| Independent six-index raw-page verification | Six trees, 80 entries each | raw-persisted-six-index-verification.json |
| Edge64 raw-page oracle | 80/80 key-locator pairs | raw-persisted-edge64-oracle.json |
| Production SQL service and VFS | 123/123 | native-sql-query-service-test.log |
| R3AR FAT32 production VFS | 17/17 | fat32-vfs-test-final-verified.log |
| R3BC App Model public API | 199 positive assertions, no failures | native-sql-application-api-test-final.log |
| R3BE hosted App Model lifecycle | 218 positive assertions, no failures | native-sql-application-lifecycle-final.log |
| R3AH fixture/package validator | 340 passed, 0 failed | fixture-crlf-verification.log |
| Native SDK ABI layout | Pass | native-abi-layout-test.log |
| Native ELF SDK demo with lifecycle qualification | Build pass; entry symbol present; 0 undefined symbols | sdk-build-lifecycle.log, native-elf-readelf-lifecycle.txt, native-elf-undefined-lifecycle.txt |
| Native link/source compatibility | 17 freestanding SQL sources; 160 Server objects; baseline and candidate each 21 undefined imports; 0 SQL-added imports | native-link-final.log |
| PE import inspection | 0 DLL imports in ordinary and qualification PE images | kernel-ordinary-pe-import-inspection.txt, kernel-qualification-pe-import-inspection.txt |

The ordinary AMD64 kernel was built with SQL API flags disabled at the Server worktree's kernel/build/amd64 path. It contains zero SQL object files. The qualification AMD64 kernel was built from the R3BM SQL tree with API, qualification, and diagnostic flags enabled; it contains 17 SQL/provider object files and links to PE and ELF. Logs and copies of both PE/ELF outputs are in E:/CodexArtifacts/NDB1R4P11R3BM. The pinned Mbed TLS 4.1.0 / TF-PSA-Crypto 1.1.0 profile verified in the isolated Server worktree.

### Debug CTest inventory

The fresh CMake Debug build registered 39 tests. Their names exactly match the accepted R3BL 39-test inventory; there were no inventory differences. The committed-source full run passed 39/39 tests in 1005.42 seconds; see `E:/CodexArtifacts/NDB1R4P11R3BM/sql-ctest-committed.log`. Inventory: database_cache_publication_test, database_heap_page_construction_test, database_index_test, database_native_io_test, database_ndb1r4p11r3aa_test, database_ndb1r4p11r3ab_test, database_ndb1r4p11r3ac_test, database_ndb1r4p11r3ad_test, database_ndb1r4p11r3ae_test, database_ndb1r4p11r3af_test, database_ndb1r4p11r3ag_native_link, database_ndb1r4p11r3ag_test, database_ndb1r4p11r3r_test, database_ndb1r4p11r3s_test, database_ndb1r4p11r3t_test, database_ndb1r4p11r3u_test, database_ndb1r4p11r3v_test, database_ndb1r4p11r3w_test, database_ndb1r4p11r3x_test, database_ndb1r4p11r3y_test, database_ndb1r4p11r3z_test, database_ndb1r4p11rah_fixture_test, database_ndb1r4p5_test, database_ndb1r4p6_test, database_ndb1r4p7_test, database_ndb1r4p8_test, database_owned_page_test, database_portable_runtime_test, database_relational_test, database_sql_test, database_sql7_test, database_sql8_test, database_sql9_test, database_sql9r_test, database_storage_tests, database_transaction_test, database_wal_page_portable_test, database_wal_portable_test, database_wal_recovery_portable_test.

## Preserved failures and corrective evidence

Initial logs were retained rather than overwritten. The first App Model run caught an obsolete assertion that treated catalog offset 6 as out of bounds; the correct invalid boundary is 7, and the committed test passes. The first SDK link exposed an aggregate-zero initialization that emitted an unresolved memset; explicit field initialization fixed the freestanding link. An early FAT32 run used the wrong image/manifest pair; the accepted R3AR candidate plus its packaged FIXTURE.MAN now passes 17/17. The first full CTest run exposed the Windows CRLF fixture-parser issue and missing ordinary kernel build prerequisite; the parser was corrected and the ordinary build was produced. A second run before the Server commit was refused by the native-link source cleanliness guard; the committed-source run is the qualification result.

The original R3AR candidate ramdisk remains SHA-256 50ce34332c34054633814a7fdeaef6fad5ee28eae3cf7c3a96cc2911abe4440c. The frozen R3BE ISO remains at its expected SHA-256 10d4a361c612c496ac2f39cb2cc9f272cd61d7166920c7458ad2bb6e8982e197.

## Scope, remaining status, and next phase

The service remains read-only and fixture/package constrained. It does not add general SQL parsing, arbitrary database opening, writes, transactions, WAL, or arbitrary catalog parsing. No QEMU or QAC work was performed. R3BH application-lifecycle guest acceptance remains pending, and R3BB independent QMP page-table Gate 9 remains UNVERIFIED; R3BM closes neither issue.

The next bounded milestone is a separate combined six-index boot-candidate qualification with its own immutable artifact, authorization, and QAC evidence. Keep the R3BH and R3BB statuses unchanged until their independent gates are met.

## Local commits

Server implementation: ee58da1979084d10703161b00f6e0ae4a13aa452. SQL implementation: 76155d45d2933125e3a42ca05e645df4aa1c258c. This report is committed separately after the implementation so the full qualification outcome remains reviewable alongside the source changes.
