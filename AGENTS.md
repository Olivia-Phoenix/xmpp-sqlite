# AGENTS.md — xmpp-sqlite

Shared C11 library consumed by `xmpp-auth` and `xmpp-persistence`; local-only repo,
no remote. Owns the single vendored SQLite 3.55.0 amalgamation under
`third_party/sqlite/` and its compile definitions (PRIVATE: `SQLITE_THREADSAFE=1`,
`SQLITE_OMIT_LOAD_EXTENSION`, `SQLITE_DQS=0`, `SQLITE_DEFAULT_FOREIGN_KEYS=1`; plus
`SQLITE_DEFAULT_FILE_PERMISSIONS=0600` on non-Windows). Provides one writer
connection plus a read-only connection pool (lazy open, reuse, cap 8 idle) and
shared statement/result helpers (exec, prepare, bind, step, reset, column copy,
`user_version`, integrity check). Every connection applies the auth protections:
`SQLITE_OPEN_NOFOLLOW`, symlink-free path and parent components, 0600 on POSIX,
`busy_timeout=5000`, WAL retry, `foreign_keys=ON`, and `synchronous`
(`xs_open()` defaults to `FULL`; `xs_open_with_sync()` selects `FULL` or
`NORMAL`, where `NORMAL` can lose recent commits on power loss).

- **Presets:** `linux-debug`, `linux-release`, `linux-asan`, `linux-tsan` and
  `win-debug`, all with `XS_WARNINGS_AS_ERRORS=ON`. From the repo: `cmake --preset <p>`,
  `cmake --build --preset <p>`, `ctest --preset <p> --output-on-failure`
  (focused adds a regex, e.g. `-R '^xs_open$'`); or run
  `../xmpp-build/scripts/run-tests.sh` / `run-tests.ps1`. The `linux-tsan` test
  preset sets `TSAN_OPTIONS=suppressions=${sourceDir}/scripts/tsan-suppressions.txt`
  for the documented SQLite WAL-index TSAN false positives (same list as `xmpp-auth`).
- **Tests:** `xs_open`, `xs_pool`, `xs_helpers`, `xs_concurrency` (4). Combined-link
  consumer test: from `xmpp-sqlite/tests/consumers`, `cmake --preset linux-debug`
  (WSL) or `win-debug` (Windows), then build and ctest with the same preset
  (`xs_consumers` 1/1; links auth + persistence + sqlite and opens both stores). The
  consumer presets pass the six sibling dirs (`XMPP_SQLITE_DIR`, `XMPP_AUTH_DIR`,
  `XMPP_PERSISTENCE_DIR`, `XMPP_I18N_DIR`, `XMPP_CRYPTO_DIR`, `OP_HASHTABLE_DIR`)
  and the shared dependency prefix since auth needs `xmpp-crypto` and
  `op_hashtable`. The `xmpp-build` runners include it as the `consumers` item.
- **Threading contract:** one owning thread per SQLite connection. `xs_writer()`
  returns a borrowed connection that callers must serialize; at most one write
  transaction on it, begun and finished on the same thread. The reader pool is
  locked internally: concurrent `xs_reader_acquire()` callers each get an exclusive
  read-only `query_only` lease (reused from idle or newly opened; never handed to
  two callers at once), run one read transaction on their own thread, finalize
  statements, then `xs_reader_release()` or `xs_reader_discard()` exactly once.
  WAL allows those reader transactions concurrently with the single writer
  transaction. `xs_pool_stats()` is safe concurrently with pool use; `xs_close()`
  is not (release/discard leases and finalize statements first). A single `xs_db`/
  connection transaction never crosses threads. Tests: `xs_concurrency` runs 4
  reader threads (pool leases, stats, `BEGIN DEFERRED` snapshots) against one
  writer connection committing transactions, tracking active leases to prove no
  connection is double-leased and pool reuse stays bounded under ASan/TSan.
- **Boundaries:** `include/xmpp_sqlite.h` is the only public header; it includes
  `<sqlite3.h>` because the API hands out `sqlite3 *`/`sqlite3_stmt *`, and is
  included only by SQL-layer files. Consumers locate it via `XMPP_SQLITE_DIR`
  (default `../xmpp-sqlite`), set `XS_BUILD_TESTS OFF`, guard
  `add_subdirectory` with `if(NOT TARGET xmpp_sqlite)`, and link `xmpp_sqlite`
  PRIVATE. `XS_BUILD_TESTS` defaults to top-level only.
