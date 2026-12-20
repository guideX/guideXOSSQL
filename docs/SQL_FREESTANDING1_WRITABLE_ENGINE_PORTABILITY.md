# SQL-FREESTANDING1 writable engine portability

**SQL_FREESTANDING1_PARTIAL**

The header codec and native file handle wrapper compile with the AMD64
guest flags. The real relational engine does not compile or link in this
profile. No freestanding transaction or recovery qualification is claimed.

## Baseline

The requested `D:/dev/guideXOS_SqlDatabase` directory was absent.
The SQL repository is `D:/dev/guideXOSSQL`, with clean main at
`fb6c01e4de54db1fd6a28cc69ab1f76f271cb080` and no commits ahead of
local remote refs. Its origin is https://github.com/guideX/guideXOSSQL.
Remote refs were not refreshed. The registered E: recovery worktree
remains on its recovery branch. Its pinned commit has two commits
absent from local remote refs.

DURABILITY6's clean detached SQL source was
`D:/dev/NDB_DURABILITY3_EVIDENCE/sql-r3bm` at
`bd85eb66b2e9ec927a605ffea08ca2822890c18b`. This is the recovered
six-index baseline used here. The Server checkpoint is
`d3417176470df2aa3613678a7a8db552e242ecc1`.
Manifest verification matched DURABILITY4 38/38, DURABILITY5 29/29,
and DURABILITY6 102/102 entries. No other SQL or Server worktree was edited.

The isolated worktree is `D:/dev/guideXOSSQL_SQL_FREESTANDING1` on
`codex/SQL-FREESTANDING1`. The starting SHA is the pinned SQL SHA above.
The worktree and branch were created without resetting existing work.
The Git commit containing this report identifies the ending SHA.

## Dependency frontier

MinGW-w64 GCC 15.2.0 and GNU ld 2.46.0.20260210 were used. The DURABILITY6
probe was rerun against the pinned source. Its 14 strict units failed.
The current probe compiled 1/13 units. The successful unit is
`database_header.cpp`. No engine link was attempted because required
objects were missing. The strict flags and complete commands are in
`D:/dev/SQL_FREESTANDING1_EVIDENCE/frontier-v2/commands.log`.

| Owner and path | Observed dependency and required behavior | Resolution |
|---|---|---|
| engine, file, relational, transaction, WAL | Missing `<memory>`; owned files, sessions and transaction lifetime | Required. Fallible ownership remains to be ported |
| page, buffer, catalog, heap, index | Missing `<vector>` or other hosted headers; mutable page and catalog storage | Required. Existing GxAllocator and portable page owners are candidates |
| relational coordinator | `<mutex>` and recursive guards; nested calls and retained views | Required. Design serialized admission and enforce view lifetime before removing guards |
| transaction and WAL recovery | Exception handling and allocation cleanup | Required. Replace fallible ownership paths with explicit status and cleanup |
| header codec | Hosted string, clock and random facilities | Codec now accepts explicit identity and time; hosted defaults remain available in the hosted build |
| native I/O | Hosted string and smart pointers around the native handle | Shared allocation-free handle owner now used by the hosted adapter |
| file backend and text frontend | Hosted stdio, filesystem and parser containers | Optional for a provider-only build, which remains unimplemented |
| compiler ABI | Memory functions and hosted runtime references | Header object requires `memcmp`, `memcpy`, `memset`; full engine references remain unresolved |

The header test object also references MinGW `__main` and `strlen`.
The test executable uses hosted startup and runtime. The header object
references the format magic and CRC functions supplied by the other
strict-compiled SQL objects. See `header-probe-v3/undefined-symbols.txt`
and `header-test.map` under the evidence directory.

## Implemented boundary

Define `GXOS_SQL_FREESTANDING` consistently for every translation unit
in a provider-only build. It changes the layout and message API of
`DbResult` to a bounded, owned diagnostic. Do not mix objects built with
different settings. The hosted build retains its string result API.
Header serialization and CRC encoding remain unchanged. CRC lookup
data is now statically initialized, avoiding local-static guard calls.

`database/portable/gx_native_file_port.h` exposes version 1 of the
native callback table and a noncopyable handle owner. It uses the same
status values and operations as the Server bridge. The table is copied
and its backing service must outlive all handles. A successful open
transfers one handle. Close consumes the handle even if the callback
fails. Destruction attempts close without reporting its result, so
callers must explicitly close and check errors. Reads and writes require
complete positional transfers and reject overflowing ranges. A successful
flush must represent a durability barrier. The wrapper requires
serialized access to each handle.

The Server bridge maps logical .gxdb and .gxwal paths to FAT-compatible
names. Its positional operations seek and restore the shared cursor.
The Server adapter in
`kernel/core/include/kernel/native_sql_file_adapter.h` checks the ABI
values and supplies conversion callbacks. A future freestanding adapter
can include the portable header directly. Server files were read only.

No complete freestanding writable API is available. The hosted
relational create/open, begin, table creation, insert, commit, flush,
close and reopen APIs remain available. The planned minimum profile
requires a fallible allocator, explicit unique identity, an explicit
clock policy, serialized session admission, and safe transaction and
view lifetimes. Unsupported operations must fail before mutation.
The existing engine owns WAL encoding and recovery. WAL sync must
precede page publication, database sync must precede checkpoint, and
an uncertain sync or publication failure requires recovery before reuse.

## Reproduction

Run from the isolated SQL worktree. Output directories must be new.

~~~powershell
$E = 'D:/dev/SQL_FREESTANDING1_EVIDENCE'
./tools/probe_sql_freestanding1_frontier.ps1 -OutputDirectory "$E/frontier-new"
./tools/probe_sql_freestanding1_header.ps1 -OutputDirectory "$E/header-new"
& D:/dev/guideXOSServer_NDB_DURABILITY6/scripts/probe-writable-sql-dependencies.ps1 `
  -SqlRoot D:/dev/NDB_DURABILITY3_EVIDENCE/sql-r3bm `
  -OutputDirectory "$E/baseline-new"
~~~

Hosted build and tests used the following isolated environment.

~~~powershell
$E = 'D:/dev/SQL_FREESTANDING1_EVIDENCE'
$env:TEMP = "$E/hosted-temp"
$env:TMP = $env:TEMP
$env:TMPDIR = $env:TEMP
$env:GX_SQL_FIXTURE_ROOT = $env:TEMP
New-Item -ItemType Directory -Path $env:TEMP
cmake -S . -B "$E/hosted-build" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$E/hosted-build" -j 6
ctest --test-dir "$E/hosted-build" --output-on-failure
~~~

The strict codec test covers the CRC known vector, header round trip,
truncation, corruption, unsupported version, bounded diagnostics and
native handle failure cases. It links into a hosted process. It does
not establish a freestanding engine executable.

## Gates

| Gate | Result | Evidence |
|---|---|---|
| A Repository and baseline | PASS | Pinned SHA and 169 manifest entries verified |
| B Hosted dependency frontier | PASS | Baseline and current compiler logs retained |
| C API and runtime contract | PARTIAL | Native handle contract established, session contract incomplete |
| D SQL portability | PARTIAL | Codec and native handle wrapper verified |
| E Engine compile and link | BLOCKED | Missing hosted ownership and containers |
| F Write, commit, close and reopen | BLOCKED | No freestanding engine |
| G WAL ordering and failure | PARTIAL | Native wrapper failures tested, engine ordering unqualified |
| H Recovery and cleanup | PARTIAL | Handle cleanup tested, freestanding recovery unqualified |
| I Hosted regressions | PASS | CTest 36/36, including transaction, WAL, catalog and index tests |
| J Server handoff | PARTIAL | Portable file boundary available, engine integration deferred |
| K Documentation and Git | PASS | Local commits and isolated worktree |

## Evidence and remaining work

Evidence is retained under `D:/dev/SQL_FREESTANDING1_EVIDENCE`.
`baseline-probe` contains the reproduced DURABILITY6 diagnostics.
`frontier-v2` contains current diagnostics and compiler versions.
`header-probe-v3` contains the strict objects, hosted test executable,
link map and SHA256 list. The hosted build and test logs are
`configure.log`, `build.log` and `ctest.log`.

The next SQL change must port ownership, containers and failure handling
through the real facade, transaction and WAL recovery paths. Qualify
allocation failure, short writes, failed sync, incomplete WAL tails,
close failure and recovery with the same provider. Compare fixed-identity
bytes with hosted SQL before pinning a writable Server checkpoint.
The portable header alone is not a Server integration candidate.
Server shutdown admission and device flush propagation remain separate
qualification risks. No guest, QAC session or physical disk was used.
No push or merge was performed.

## Build results and hashes

Hosted build passed and CTest passed 36/36 in 246.22 seconds.
The strict frontier probe produced one production object out of 13.
No engine link map exists. The hosted header test map is available
for inspection.

| Artifact | SHA256 |
|---|---|
| header-probe-v3/database_header.o | 47910D7DA8FCE29482CA09B84D2836B7969A4D5A7BF2052819CC51E8A5A3B640 |
| header-probe-v3/header-test.exe | B80F007569AC1E29E91DE9B443A18C40612B91EE0D91803840FC8BB5A3DA751A |
| hosted-build/libgxos_database.a | 9F1B255763307C00549BC9AB8F52E6485D22EC29BB34A72BA4983BB65D45EA8E |
| ctest.log | D8F38639EBF41674EA254F0507BC6192ED458FE4E048E49E50935B6381B903BE |
| frontier-v2/commands.log | 07CB7BB4244B60A3327B0270B233B5BD88B7A8F9CEA590CBA08E60423769BBED |

The implementation commit contains the codec, result profile, native
handle owner, tests and probes. The following documentation commit
records these results. Use `git log -2 --format=fuller` and
`git status --short --branch` for the final local revision and status.
