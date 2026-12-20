# SQL-FREESTANDING2 — Writable runtime portability

**SQL_FREESTANDING2_PORTABLE_WRITABLE_ACCEPTED**

The provider-only SQL engine creates tables, inserts rows, commits through the
SQL WAL, publishes and synchronizes database pages, closes, reopens and reads
committed rows. The strict engine executed with a controlled file provider
and in a freestanding PE with no DLL imports. Server guest qualification
remains for the integration phase.

## Baseline and closure

| Item | Value |
|---|---|
| Starting SQL SHA | 658c26e6ceddc29ae9dbb12d861c01c4bcceb674 |
| Starting branch | codex/SQL-FREESTANDING1 |
| Worktree | D:/dev/guideXOSSQL_SQL_FREESTANDING2 |
| Branch | codex/SQL-FREESTANDING2 |
| Qualified implementation SHA | c19a4e189d01cbfee1338c5450d2d3c61199c8b8 |
| Server inspected | d3417176470df2aa3613678a7a8db552e242ecc1, codex/NDB-DURABILITY6 |

The documentation commit containing this report is the ending SQL revision.
Its full SHA, final status and local commit list are recorded in the phase
evidence file git-closure.txt. The implementation SHA above is the revision
used for the final strict build. Recording the documentation commit's own
hash inside the commit would change that hash.

Preflight verified the SQL and Server repository identities, worktrees, branch
and local tracking state, Git integrity and the F1 evidence manifest of 55
entries. SQL F1 was clean apart from its ignored a.exe. The isolated branch
started at the verified F1 commit. Local SQL main was
fb6c01e4de54db1fd6a28cc69ab1f76f271cb080. F1 had four commits absent from
local main and no upstream. Remote refs were not refreshed. Process and
ignored-file observations are in preflight.txt. The original SQL and Server
worktrees and recovered artifacts were preserved. No push or merge occurred.

## Reproduction of F1

F1 reported 36/36 hosted tests and 1/13 strict production units. The same
strict compiler, target and flags reproduced 1/13 before implementation.
The successful unit was database_header.cpp. F1's header and native handle
boundary were useful foundations. The hosted relational facade could neither
compile nor link under those constraints.

The frontier directory contains commands, version information, per-unit logs
and results.txt. This matrix records the first actionable error and the role
in the minimum write path. Paths are relative to database/.

| Original unit | First missing header | Role and correction |
|---|---|---|
| database_engine.cpp | memory in database_engine.h:9 | Hosted factory and owned files. The provider-only session owns its handles directly. |
| database_file.cpp | memory in database_file.h:17 | Hosted file owner. NativeFilePort and shared header and page codecs supply the required operations. |
| database_header.cpp | none | Required and retained in the strict build. |
| database_native_io.cpp | memory in database_native_io.h:5 | Hosted adapter around the native port. The strict session uses the port directly. |
| database_relational.cpp | memory in database_relational.h:21 | Hosted recursive coordinator, catalog and recovery. Session admission and bounded SQL recovery own the strict path. |
| database_transaction.cpp | memory in database_transaction.h:25 | Hosted transaction ownership and exception cleanup. Shared commit protocol and portable page overlay serve both paths. |
| database_wal.cpp | memory in database_wal.h:30 | Hosted WAL file ownership and containers. Shared header, record, page-image and scan codecs serve the strict path. |
| database_buffer.cpp | memory in database_file.h:17 | Hosted cache ownership. The strict session stages pages in the portable transaction overlay. |
| database_catalog.cpp | string in database_catalog.h:35 | Hosted catalog strings and vectors. Bounded SQL2 catalog uses shared record prefixes. |
| database_heap.cpp | memory in database_heap.h:26 | Hosted row and page ownership. Shared row encoding and heap page builders supply the write path. |
| database_index.cpp | string in database_index.h:27 | Index maintenance is outside the bounded profile. Hosted index support remains available. |
| database_page.cpp | vector in database_page.h:7 | Hosted page owner. Shared portable page codec and allocated byte arrays serve the strict path. |
| database_io.cpp | cstdio in database_io.h:13 | Hosted filesystem backend. Native callbacks provide the required I/O. |

These are the first errors, with complete diagnostics in the logs. Hosted
headers also introduce strings, vectors, smart pointers, recursive mutexes
and allocation and exception machinery. Diagnostic builds with hosted
headers showed exception unwinding and hosted allocation references. The
text parser and its map containers remain hosted. The strict build does not
require those headers or services. Its only unresolved engine symbols are
memcmp, memcpy and memset.

## Design and production changes

The interface is WritableDatabase in database/database_writable.h. It is a
SQL-owned bounded relational profile. It shares the actual SQL database header,
page format, heap builders, transaction overlay, row encoder, catalog record
prefixes, WAL header codec, WAL record and page-image codecs, scanner,
recovered pages and commit ordering with the hosted implementation. The
hosted Database and Transaction facade remains available. The strict profile
owns its session and recovery orchestration and does not compile the hosted
facade. This avoids introducing a replacement C++ standard library.

database_record_codec.* extracts shared row encoding and catalog prefixes.
database_wal_codec.* shares WAL header encoding and validation.
database_commit_order.h orders BEGIN, page images, optional header image,
COMMIT and WAL synchronization for both coordinators. The hosted coordinator
retains WAL on uncertain commit and blocks further writes until recovery.
Its close path avoids publishing a dirty header after uncertain COMMIT while
preserving established close behavior after a known durable cache failure.
The hosted transaction test covers a sync that persisted but reported failure.
The bounded catalog and writable coordinator are in database_writable_catalog.*
and database_writable.*. Result statuses add Busy and UnsupportedOperation.
CMake includes the new production sources and the hosted interoperability
driver. The focused tests and build scripts are listed in the Git diff.

The caller owns the session object, allocator context and callback services.
The session copies callback tables. GxAllocator supplies aligned allocation,
paired release, maximum allocation and alignment. Arrays, page images and
recovery buffers use that allocator and are released on failure or close.
Allocation failure returns an explicit status. The caller supplies a nonzero
16-byte database identity and a creation time in Unix nanoseconds. Zero
time is stored as supplied. No hosted clock or random generator is invoked.

One session admits one operation at a time using an atomic flag. Overlapping
or reentrant calls return Busy. The caller must retain exclusive ownership of
a transaction across begin through commit or rollback, and must not destroy
the session during a call. Row text and blob output borrow session scratch
until the next call. Explicit close reports errors. Destruction releases
handles without reporting errors. Separate sessions accessing the same files
require external exclusion.

## Supported surface and file compatibility

The API supports create, open, begin, createTable, insert, describe, readRow,
commit, rollback and close. It supports Boolean, Int32, Int64, Float64, Text
and Blob, with nullable columns. Fixed values use their bit representation.
Names are UTF-8, at most 64 bytes. The profile permits eight tables, eight
columns per table, 64 modified pages per transaction and a single catalog
root page. Page sizes follow the existing SQL format. A row must fit on one
heap page. The WAL has the existing 64 MiB limit.

The profile reads the SQL2 catalog and empty SQL1 catalog. Catalog
continuations, SQL3/SQL4 catalog features, indexes, constraints, defaults,
foreign keys, updates, deletes and the SQL text frontend are outside the
profile. Unsupported catalog features fail explicitly. The API exposes no
operations for these features; unsupported() returns UnsupportedOperation.
Files use the existing SQL database and WAL formats. Interoperability tests
exercise hosted-to-strict and strict-to-hosted reads, appends and recovery.
The hosted engine retains its broader format and feature support.

## Durability and recovery

Commit first stages the catalog and modified pages. The shared commit routine
writes BEGIN, PAGE_IMAGE records, an optional HEADER_IMAGE and COMMIT. It
requires a successful WAL flush before database page or header writes.
Database flush must succeed before the strict API acknowledges commit.
The WAL remains available until checkpoint. Any failed WAL write or barrier,
or failed database publication or barrier, returns CommitFailed and requires
close and reopen. A failed barrier can have persisted the transaction.

Recovery validates the WAL header, identity, checksums, transaction ordering,
page images and required extent coverage before replay. It replays committed
transactions, synchronizes the database, validates pages and checkpoints
afterward. A partial record or uncommitted tail is discarded according to
the scanner's rules. Complete corrupt records and unsupported formats are
rejected. A failed recovery leaves the WAL available for a later attempt.
Checkpoint rewrites and truncates the WAL after database synchronization.
The existing single WAL header has no redundant copy. A torn header or
unrecoverable database header can require external repair.

## Build and link

The qualified tools are MinGW-w64 GCC 15.2.0 and GNU ld 2.46.0.20260210,
target x86_64-w64-mingw32. The build uses C++14, freestanding mode, no
exceptions, RTTI or C++ standard headers, AMD64 large model, no red zone,
MMX or SSE, no PIC or PIE, and no stack probes or stack protector.
The exact production command flags are

~~~text
-std=c++14 -ffreestanding -O2 -Wall -Wextra -nostdlib
-fno-builtin -fno-exceptions -fno-rtti -DGXOS_BARE_METAL
-DGXOS_SQL_FREESTANDING -m64 -mcmodel=large -mno-red-zone
-mno-mmx -mno-sse -mno-sse2 -fno-pic -fno-pie
-mno-stack-arg-probe -fno-stack-check -fno-stack-protector -nostdinc++
-I <SQL>/database -I <SQL>/database/portable
~~~

All strict translation units must use GXOS_SQL_FREESTANDING consistently.
It changes DbResult's representation. Hosted and strict objects using that
type must not be mixed across an ABI boundary.

The 18 linked production objects are listed below. The original header unit
remains included. The other original units are replaced in this profile by
the shared core and SQL-owned session described above.

~~~text
database/database_format.cpp
database/database_checksum.cpp
database/database_header.cpp
database/database_record_codec.cpp
database/database_wal_codec.cpp
database/database_writable_catalog.cpp
database/database_writable.cpp
database/portable/gx_allocator.cpp
database/portable/gx_array.cpp
database/portable/gx_heap_page_builder.cpp
database/portable/gx_page_codec.cpp
database/portable/gx_recovered_pages.cpp
database/portable/gx_transaction_pages.cpp
database/portable/gx_transaction_page_index.cpp
database/portable/gx_transaction_page_overlay.cpp
database/portable/gx_wal_record.cpp
database/portable/gx_wal_page_image.cpp
database/portable/gx_wal_scan.cpp
~~~

The build links the objects with ld -r. The engine has only the three memory
references above. The bare entry supplies those routines, a fixed allocator
and a controlled file provider. GNU ld --no-undefined links the entry and
engine directly with no hosted startup or libraries. The resulting PE has
no DLL imports and exits successfully on the Windows host. The link map
contains the writable coordinator and WAL implementation. The host-backed
driver separately uses real files to establish interoperability.

The bare link command uses ld --no-undefined --no-insert-timestamp
--subsystem console --entry gx_sql_freestanding_entry -Map bare.map
-o bare.exe bare-entry.o writable-engine.o. The qualification log records
the absolute paths and the complete hosted-driver link commands.

From the SQL worktree, use new output directories. Build the hosted driver
before running the qualification script.

~~~powershell
$E = 'D:/dev/SQL_FREESTANDING2_EVIDENCE'
$env:TEMP = "$E/temp"
$env:TMP = $env:TEMP
$env:TMPDIR = $env:TEMP
$env:GX_SQL_FIXTURE_ROOT = "$E/temp/fixtures"
cmake -S . -B "$E/hosted-build" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$E/hosted-build" -j 4
ctest --test-dir "$E/hosted-build" --output-on-failure
./tools/build_sql_freestanding2.ps1 -OutputDirectory "$E/engine-new"
$driver = "$E/hosted-build/sql_writable_interop_hosted.exe"
./tools/qualify_sql_freestanding2.ps1 -OutputDirectory "$E/qualification-new" -HostedDriver $driver
~~~

The scripts record the complete compiler and linker commands, target,
versions, revision, symbols, maps and hashes. They require a new output
directory and set phase-owned temporary paths.

## Changed files

Production changes cover CMakeLists.txt and the catalog, file, heap,
relational, result, transaction and WAL sources under database/. New SQL
files are database_commit_order.h, database_record_codec.cpp/.h,
database_wal_codec.cpp/.h, database_writable_catalog.cpp/.h and
database_writable.cpp/.h. The hosted transaction test was extended.
New tests are sql_writable_freestanding_entry.cpp,
sql_writable_freestanding_test.cpp, sql_writable_host_files.h,
sql_writable_interop_hosted.cpp and sql_writable_interop_strict.cpp.
The two PowerShell scripts are under tools/. The complete file list is
available with git diff --name-status 658c26e HEAD.

## Test evidence

Evidence lives in D:/dev/SQL_FREESTANDING2_EVIDENCE. The qualified build is
qualification-verified. Its engine/commands.log and qualification-commands.log
record the exact commands. The engine/undefined.txt and bare.map establish
link closure and the linked SQL symbols. The strict-test executable passed
the lifecycle and fault-injection suite. The bare executable passed creation,
commit, interrupted publication, recovery and readback.

The controlled provider distinguishes live and durable bytes. Tests cover
fresh creation, exact row and schema readback, empty tables, multiple pages,
ordering of WAL and database synchronization, allocation failures during
writes and open, failed reads, short writes, failed WAL and database sync,
persisted-but-failed sync, incomplete tails, corrupt complete records,
invalid ranges, failed opens and closes, unsupported calls and resource
release. The interoperability sequence alternates hosted and strict writers,
including exits immediately after commit, and verifies the resulting data.
The hosted suite includes parser, catalog, index, transaction, WAL, recovery,
native I/O, cache publication and file wrapper tests. See ctest-verified.log
for the final 36-test result and ctest-correction.log for the targeted
cache-publication and transaction rerun. The earlier ctest-final.log exposed
a close-path regression that was corrected in the qualified revision.

| Artifact | SHA256 |
|---|---|
| qualification-verified/engine/writable-engine.o | 97515B8FF4A2EA7397E41D251F7621EC796199A643853CC4A83037DF43FC8DAD |
| qualification-verified/bare.exe | C00FC7C4FE9394EC2847451619E8B7D53C50743AD2504638DF848D994B198812 |
| hosted-build/libgxos_database.a | 00C5C15D3F2BF645D369A7735C0F8FD7EE9091B275F5DA786222B5D0C75E0446 |

The phase manifest and verification results are in manifest-sha256.csv
and manifest-verification.txt. The earlier shared-TEMP cleanup impact remains
undetermined. This phase used its own temp directory and explicit fixture
root without recursively cleaning shared TEMP.

## Server handoff

Pin SQL c19a4e189d01cbfee1338c5450d2d3c61199c8b8 for the qualified
implementation, or the documentation commit recorded in git-closure.txt.
Use the 18 source files and flags above, the headers they include under
database/ and database/portable/, and the same consistent profile define.
The Server NDB-DURABILITY6 contract was inspected read-only. Its
kernel/core/include/kernel/native_sql_file_adapter.h contains ABI checks and
gx_db_file_* forwarding callbacks. The existing hosted adapter header also
includes hosted SQL headers, so the integration should construct the
NativeDatabaseFileApi table from those same callbacks using the portable
gx_native_file_port.h boundary.

The table supplies open, size, positional read/write, truncate, flush, close,
exists and remove. A successful open transfers one handle. Close consumes it
even on error. A successful transfer must cover the full requested range.
The Server bridge maps .gxdb and .gxwal paths and serializes cursor operations.
Flush must propagate the device durability barrier and its errors. The
allocator must provide aligned, fallible allocation and paired release with
stable context lifetime. Supply a unique identity and explicit creation time.
Provide memcpy, memmove if required by the wider kernel, memset and memcmp
with the target ABI. The qualified engine itself references only memcpy,
memset and memcmp.

Integrate a single owned session first. Serialize access to each native
handle and keep the service alive until all handles close. On CommitFailed
or RecoveryRequired, close and reopen to resolve the outcome. Check close
errors. Do not checkpoint or discard WAL after failed synchronization.
The Server integration must verify shutdown admission, device flush
propagation, file creation and naming, allocator alignment and limits,
memory routine ABI, and actual guest crash and reboot behavior. No Server
source was changed and no QAC or guest qualification was performed.

## Acceptance gates

| Gate | Result | Evidence |
|---|---|---|
| A Repository and baseline | PASS | preflight.txt, F1 manifest verification |
| B Compiler blockers | PASS | frontier/results.txt and per-unit logs, 1/13 |
| C Ownership and design | PASS | Design and dependency matrix above |
| D Production implementation | PASS | SQL implementation commits and focused tests |
| E Strict compilation | PASS | qualification-verified/engine, 18/18 |
| F Real engine linking | PASS | bare.map, no DLL imports, successful bare execution |
| G Write and reopen | PASS | strict-test and cross-process interoperability |
| H WAL ordering and errors | PASS | controlled barriers and failure injection |
| I Recovery and cleanup | PASS | crash, tail, corruption and allocation tests |
| J Hosted regressions | PASS | ctest-verified.log, 36/36 |
| K Server handoff | PASS | Contract and integration instructions above |
| L Git and documentation | PASS | Local commits and git-closure.txt |

The recommended next phase is Server integration of the bounded profile,
followed by native guest durability and reboot qualification. Host-backed
execution does not establish physical device durability or guest ABI
qualification.
