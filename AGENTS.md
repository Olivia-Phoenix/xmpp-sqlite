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
  `../xmpp-build/scripts/run-tests.sh` / `run-tests.ps1`.
- **Tests:** `xs_open`, `xs_pool`, `xs_helpers`. Combined-link consumer test:
  from `xmpp-sqlite/tests/consumers`, `cmake --preset linux-debug` (WSL) or
  `win-debug` (Windows), then build and ctest with the same preset (`xs_consumers`
  1/1; links auth + persistence + sqlite and opens both stores). The consumer
  presets pass the six sibling dirs (`XMPP_SQLITE_DIR`, `XMPP_AUTH_DIR`,
  `XMPP_PERSISTENCE_DIR`, `XMPP_I18N_DIR`, `XMPP_CRYPTO_DIR`, `OP_HASHTABLE_DIR`)
  and the shared dependency prefix since auth needs `xmpp-crypto` and
  `op_hashtable`. The `xmpp-build` runners include it as the `consumers` item.
- **Boundaries:** `include/xmpp_sqlite.h` is the only public header; it includes
  `<sqlite3.h>` because the API hands out `sqlite3 *`/`sqlite3_stmt *`, and is
  included only by SQL-layer files. Consumers locate it via `XMPP_SQLITE_DIR`
  (default `../xmpp-sqlite`), set `XS_BUILD_TESTS OFF`, guard
  `add_subdirectory` with `if(NOT TARGET xmpp_sqlite)`, and link `xmpp_sqlite`
  PRIVATE. `XS_BUILD_TESTS` defaults to top-level only.
