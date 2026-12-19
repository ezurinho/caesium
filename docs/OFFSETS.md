# Live Roblox offsets

Caesium only runs in a Roblox process when it has offsets for the build that is
running **right now**. Older numbers are never reused.

## Which build is live

Roblox installs each client under
`%LOCALAPPDATA%\Roblox\Versions\version-<16 hex>\`. The hash is read from the
loaded host path (`...\Versions\version-c1f9d027352b4852\RobloxPlayerBeta.exe`).
When the host path has no `version-` folder (custom launcher), the newest
`version-*` folder under the default Versions root is used.

Normalization accepts `version-<hash>`, uppercase, or the bare hash; anything
that is not 16 hex characters after normalization is refused, so a value can
never turn into a path.

## Where offsets come from

Checked live on 2026-12-19:

| Source | URL | Answer for the live build | Used |
| --- | --- | --- | --- |
| rbxoffsets (verified tier) | `https://rbxoffsets.com/api/v1/windows/offsets/version-<hash>/json` | `302` to object storage, `200`, 552,676 bytes, 1520 numeric offsets | first |
| rbxoffsets info | `https://rbxoffsets.com/api/v1/windows/version` | `200`, `version`, `displayVersion`, `previousVersion`, `offsets.supported`, `stored` | display version and availability hint |
| exopanda mirror | `https://exopanda.com/api/version/<hash>` | `200`, same document (`Source: rbxoffsets`) | second |
| imtheo | `https://offsets.imtheo.lol/roblox/offsets.json` | `403` `{"error":"This version is not publicly accessible, please provide auth token"}` | third (kept for when it opens) |
| imtheo version | `https://offsets.imtheo.lol/roblox/version` | `200`, plain text `version-<hash>` | not queried |
| bottega | `https://bottega-lol-offsets.vercel.app` | `200` HTML page | not queried: web page, not a machine document |

Live build at the time of writing: `version-c1f9d027352b4852`
(0.751.0.7511602, released 2026-12-19T00:47:33Z); previous
`version-43c2aca1168645f1`. Both resolve: `1520` and `1503` numeric offsets.

The bundled fixture `tests/fixtures/offsets_version_live.json` and
`tests/fixtures/offsets_live_sample.json` are trimmed captures of the real
answers (the sample keeps 4 classes, 12 fields).

## Document shape

```json
{
  "Source": "rbxoffsets",
  "Roblox Version": "version-c1f9d027352b4852",
  "Client Version": "0.751.0.7511602",
  "Total Offsets": 1521,
  "Offsets": { "Class": { "Field": 168 } }
}
```

`parse_offsets_document` accepts only an object whose `Roblox Version` matches
the requested hash and whose `Offsets` table has at least one class. Fields that
are not numbers, negative, or above 1,000,000 are dropped. A body with an
`error` string is reported as a refusal, not as empty offsets.

## Cache

`%APPDATA%\Caesium\offsets\version-<hash>.json` (via `paths::app_data_directory`):

```json
{ "schema": 1, "hash": "...", "version": "version-...", "display_version": "...",
  "source": "...", "fetched_at": 1797667200, "offsets_sha256": "...", "count": 1520,
  "offsets": { } }
```

- `offsets_sha256` is recomputed on load over the canonical `offsets` object; a
  mismatch discards the cache and forces a fetch.
- A cache is fresh for 24 hours; older entries are refreshed. A cache for
  another hash is never read.
- Writing goes through the same path helper as settings (`paths::write_text`).

## Refusal rule

`offsets::ensure()` returns `ok=false` with
`no offsets published yet for version-<hash>: <per-source failures>` and the
status line `offsets: version-<hash> not available yet - not attaching` when no
endpoint has a matching document. `PlayerBridge::initialize` calls it before
the signature scan and returns
`... - not attaching` to the UI, so RUN is refused instead of using older
offsets. The last state is also written into engine diagnostics under
`runtime.offsets`.

## Tests

`tests/test_common.cpp`:

- `offsets_hash_normalization_and_client_paths`
- `offsets_parse_real_captured_documents` (real fixtures, wrong build, error body, HTML)
- `offsets_fetch_falls_back_and_caches_per_version` (rbxoffsets 502 → exopanda; all down; cache hit with zero network; tampered cache; stale cache; unknown build refused; bad hash refused)
- `offsets_live_fetch_opt_in` (runs only with `CAESIUM_LIVE_OFFSETS=1`, optional `CAESIUM_LIVE_HASH`)

```powershell
$env:CAESIUM_LIVE_OFFSETS = "1"
build\bin\Release\test-common.exe
```

Live run result on this PC: `offsets: version-c1f9d027352b4852 from rbxoffsets
(rbxoffsets) (1520)` and `version-43c2aca1168645f1 ... (1503)`; 41/41 checks pass.
The DLL/UI still need the offsets consumer wired to these values (the bridge
scans signatures today); the availability gate itself is already in place.
