# libpng → Safe C port

Branch: `safe-c`. Toolchain: `/Users/cristian/Tools/safe-c-macos-arm64/bin`
(Safe C 0.5.27). On macOS export `SDKROOT=$(xcrun --show-sdk-path)` first.

## Status

- **Front-end gate green on all 16 core files** (0 Safe C errors; table below).
- **The Safe C build runs**: it decodes and re-encodes the test images to
  **byte-identical pixels** against the stock build
  (see [Benchmark](#benchmark)).
- **ARM64 NEON is enabled** with Safe C 0.5.27's function-level `__unsafe`
  SIMD support; other architecture-specific assembly paths remain disabled
  until their cursor contracts are ported.

`scripts/safe-c/safe-c-check.sh` runs the front-end tier
(`safecc -fsafe-c -fsyntax-only -ferror-limit=0 -Wno-unused-unsafe -I. -mllvm
-safe-c-ownership=false`; no `-w`: only `-Wunused-unsafe` is silenced) and is
the gate; the ownership tier is counted and documented, not gated (it reports
~110–180 header-level errors per file, e.g. `png.h` pointer-to-pointer
parameters and `pngstruct.h` borrow fields, even in files that pass
front-end).

| file | front-end errors |
|---|---:|
| png.c | **0** |
| pngerror.c | **0** |
| pngget.c | **0** |
| pngmem.c | **0** |
| pngpread.c | **0** |
| pngread.c | **0** |
| pngrio.c | **0** |
| pngrtran.c | **0** |
| pngrutil.c | **0** |
| pngset.c | **0** |
| pngsimd.c | **0** (ARM64 NEON enabled under `__SAFE_C__`) |
| pngtrans.c | **0** |
| pngwrite.c | **0** |
| pngwio.c | **0** |
| pngwtran.c | **0** |
| pngwutil.c | **0** |
| **total** | **0** |

## What was done

- `pngconf.h`: `PNG_ALLOCATED` drops the unverifiable `__malloc__` attribute
  under `__SAFE_C__`; new macros expanding to nothing for other compilers:
  `PNG_NULLABLE`, `PNG_COUNTED_BY(n)`, `PNG_SINGLE` (`__single`),
  `PNG_NULL_TERM`, `PNG_BYTES_VIEW`, `PNG_UNSAFE_BEGIN`/`PNG_UNSAFE_END`
  (`__unsafe { … }` under Safe C, `do { … } while (0)` elsewhere),
  `PNG_UNSAFE_INDEXABLE` (defined for portability to toolchains that infer
  struct-pointer parameters `__single`) and `PNG_SIMD_UNSAFE` for the
  function-level SIMD trust boundary.
- `pngtarget.h`: ARM `check.h` remains enabled under `__SAFE_C__`; the other
  architecture check headers stay disabled until their SIMD kernels are
  ported. `arm/` uses `PNG_SIMD_UNSAFE` and unchecked local cursors only in
  the NEON kernels, with a checked palette adapter at the libpng state
  boundary.
- `pngpriv.h`: sanctioned conversion helpers, each documented, with
  plain-build fallbacks: `png_io_file`, `png_mutable_bytes`, `png_row_view`,
  `png_row_buf_view`, `png_try_row_view`, `png_prev_row_view`, `png_alloc_*`
  (typed allocator casts), `png_str_len*`, `png_bytes_view`; view forges
  (`forge_bytes`, `forge_cbytes`, `forge_bytes_off`, `forge_cbytes_off`,
  `forge_u16`, `forge_color`, `forge_ccolor`, `forge_u16pp`, `gamma16_row`);
  both-sides-forging memory ops (`PNG_MEMCPY_TO`/`PNG_MEMSET_TO`); the
  `PNG_ZS_REFRESH` z_stream count-group refresh (expands to `field = field`
  under Safe C, `(void)0` elsewhere); raw-offset field readers for fields
  the checker cannot see (`png_malloc_fn_of`, `png_flags_of`/
  `png_set_flags`, `png_compbuf_next_of`, `png_read_filter_of`).
- Struct annotations: `PNG_NULLABLE` callback fields (`pngstruct.h`),
  `PNG_COUNTED_BY` on `iccp_profile`, `text`, `save_buffer`, `read_buffer`,
  `pcal`/`sPLT` arrays, etc. Note: `__counted_by` forced a few member
  reorders in the *opaque* `png_struct_def`/`png_info_def` (count declared
  before pointer, e.g. `read_buffer_size`/`read_buffer`). Those layouts are
  therefore Safe-C-build-only; both structs are opaque to applications
  (accessed via the `png_get_*` API), so this is not an ABI break. The
  public, non-opaque `png_sPLT_t` deliberately keeps its member order.
  Counted pointers are always assigned together with their count (the
  checker refuses separate assignments), e.g. `png_push_save_buffer` assigns
  `save_buffer`/`save_buffer_max` through `_Set` after the allocation
  succeeds; on OOM nothing is half-updated (`png_error` does not return).
- Row/buffer walks forge bounded views at entry
  (`__unsafe_forge_bidi_indexable` inside `PNG_UNSAFE_BEGIN`); every
  `__unsafe` site carries a comment stating what it trusts. Forge sizes are
  **byte counts** (the third argument of
  `__unsafe_forge_bidi_indexable(T*, p, n)` is the view's byte size, not an
  element count); multi-byte element forges go cleanly only through
  `void *` (or bytes) then a cast to the typed view. `PNG_BIDI_DECL` takes
  the element count and multiplies by `sizeof(type)`; row buffers forge
  `height * |row_step|` (`PNG_ROW_BUFFER_ELEMENTS`), local rows forge
  `png_get_rowbytes`, the colormap forges `PNG_IMAGE_COLORMAP_SIZE`,
  `cp->memory` forges `cp->size`, and the 16-bit background row forges
  `width * outchannels`.
- Nullability: `_Nullable` on the getters/creators that can return NULL
  (`png_get_rows`, `png_get_signature`, `png_get_user_chunk_ptr`,
  `png_get_error_ptr`, `png_get_io_ptr`, `png_get_mem_ptr`,
  `png_set_longjmp_fn`, `png_create_{read,write}_struct{,_2}`,
  `png_create_info_struct`, `png_zalloc`, the internal
  `png_malloc_base`/`png_malloc_array`/`png_realloc_array`, the
  `mem_ptr`/`malloc_fn`/`free_fn` params and struct members).
  `png_malloc`/`png_calloc`/`png_malloc_warn`/`png_malloc_default` keep
  nonnull declarations + wrapped returns — annotating them `_Nullable`
  cascades ~10 fake null checks at call sites where NULL is impossible
  (`png_error` does not return); a full nullability pass over the public API
  is future work. `png_free`'s `__unsafe` wrappers are required only where
  the operand is a struct pointer or pointer-to-pointer (`png_info *`,
  `png_text *`, `png_sPLT_t *`, `png_uint_16 **`, …), which Safe C refuses
  as `void *`, plus `png_zfree`'s first-arg cast; plain typed pointers need
  no wrapper. The `= NULL` wrappers survive only where the target is still
  inferred nonnull (out-param pointees, `local_row`, `next`, the
  `text`/`max_text` count-group). `pcal_params` and the `gamma_16` tables
  use `_Nullable` on both pointer levels, so their NULL stores need no
  workaround.
- errno diagnostics: `png_image_error_errno()` (`png.c`) appends
  " (errno=N)" by hand — `strerror()` is rejected by safecc (shared static
  buffer, data race) and `snprintf()` is unavailable under libpng's C89/POSIX
  API restriction (`_POSIX_SOURCE` hides the C99 declaration on macOS).
  `png_image_error`'s message parameter is `_Noescape` (`PNG_NOESCAPE`).
- `png_format_number` has a single body (only the cursor setup and the
  return are `#ifdef __SAFE_C__`); it returns a cursor into the caller's
  buffer through a documented wrapper; callers read it as a NUL-terminated
  string.

## Runtime traps (all fixed — the build runs)

The front-end gate is `-fsyntax-only`, so the following run-time traps were
found by actually running the Safe C build (the `bench/` harness, `-O0` build
for accurate panic line numbers). All are fixed; the Safe C build runs to
completion and is pixel-identical to the stock build.

- **Bounded cursors / re-forge:** the one-past-the-end plain conversions in
  `png_do_packswap` (`row_end`), `png_do_strip_channel` (`ep`) keep their loop
  cursors `__bidi_indexable`; the four `pngpread.c` cursor advances
  (`save_buffer_ptr` / `current_buffer_ptr`) re-forge the advanced cursor with
  `__unsafe_forge_single` before the plain store.
- **`png_do_check_palette_indexes`** (`rp`, pngtrans.c). Its loops dereference
  `row_buf[rowbytes]` on the first iteration; `row_buf` sits 31 bytes into the
  `big_row_buf` allocation with 17 bytes of padding after, so the byte at
  index `rowbytes` is genuinely allocated. The loop cursor is now a
  `png_row_view(row_buf, rowbytes + 1)` sub-view.
- **Hardened `memcpy`/`memset`/`memcmp`/`fread`/`fwrite` on plain pointers.**
  A plain `T *` (param/field/local) has a runtime view of exactly **one**
  element, so any multi-byte copy/memset/compare or `p[i]` with `i>0` traps
  ("Bounds check failed"). Fixed at the call sites with the both-sides-forging
  `PNG_MEMCPY_TO`/`PNG_MEMSET_TO` helpers (pngmem, pngpread, pngread, pngrutil,
  pngrtran, pngset, pngwrite, pngwutil), or by keeping a cursor
  `__bidi_indexable`. `strlen` is **not** hardened (scans to NUL, no check).
- **`_View z_stream` count-group stores** (the biggest class) — see the
  runtime-rules section below. Fixed the six loop/claim sites in `pngrutil.c`
  (`png_inflate`, `png_inflate_read`, `png_read_IDAT_data`) and `pngwutil.c`
  (`png_text_compress`, `png_compress_IDAT`) with the fresh-forged-pair
  pattern.
- **Count-group store on a single-element allocation** — `png_set_text_2`
  (`text`/`max_text`, pngset.c): `png_realloc_array` returns a `PNG_SINGLE`
  view, so `info_ptr->text = new_text` did not extend the field's extent and
  the following `max_text` store trapped. Fixed by forging a `void *` view of
  `max_text * sizeof(png_text)` (multi-byte element forges cleanly only via
  `void *`) and pairing it with the count — the same pattern as
  `iccp_profile`.
- **Row-buffer off-by-one** — `png_combine_row` (`spv`, pngrutil.c): the Safe C
  path forged the `row_buf` view at offset 0 (the filter byte) instead of
  offset 1 (the plain path is `row_buf + 1`), so every decoded row was shifted
  right by one byte (the filter byte leaked into the data). Fixed by forging
  the full `rowbytes + 1` buffer and stepping past the filter byte.
- **`png_free_buffer_list` / `png_compbuf_next_of`** (pngwutil.c): reading
  `list->next` of a malloc'd `png_compression_buffer` tripped the UBSan
  object-size check (the compiler cannot recover the element's allocation size
  from the `__single` view). Fixed with a raw-offset load
  (`png_compbuf_next_of`, the `png_malloc_fn_of` pattern).
- **`zbuffer_list->output` read as a single byte** (pngwutil.c, the
  `Z_STREAM_END` branch of `png_compress_IDAT`): the raw `output[1]` field read
  gave a one-byte view, but `optimize_cmf` reads 2 bytes and the io callback
  `fwrite`s `size` bytes. Fixed by forging the real `zbuffer_size` view (as the
  sibling branches already did).

## Verification

- Plain (stock clang) CMake build of `libpng.a` succeeds; `pngtest` against
  `pngtest.png` exits 0.
- All 16 files compile to Safe C objects (safecc 0.5.27), including the ARM
  NEON filter and palette kernels.
- The Safe C build runs: `bench/bench-safec` decodes + re-encodes
  `big-rgb.png` (2000×2000 RGB8), `big-ga16.png` (1000×1000 gray+alpha
  16-bit) and the interlaced `pngtest.png` (91×69 RGBA) to pixels identical
  to the stock build (`cmp`-clean).

## Safe C runtime: empirically-verified rules

These were verified with targeted experiments (safecc 0.5.27,
`-mllvm -safe-c-ownership=false`) while fixing the runtime traps. They are the
rules the port's `__unsafe` sites rely on.

**Views and extents.**
- A plain `T *` (param/field/local) has a runtime view of exactly **one**
  element (`sizeof(T)` bytes). Byte-typed `T`: any multi-byte
  `memcpy`/`memset`/`memcmp`/`fread`/`fwrite` or `p[i]` with `i>0` traps.
  Struct-typed `T`: `memset(p, 0, sizeof *p)` is fine.
- Local arrays have the **full** view. Hardened-libc `malloc` results carry a
  **sized** view (survives a `void *` round-trip). Forged views are trusted at
  the forge site. Plain (unannotated) fields **strip** the view on store/load.
- `memcpy`/`memset`/`memcmp`/`fread`/`fwrite` are all hardened (check the
  runtime view of their buffer args); `strlen` is **not**.
- An `__unsafe { … }` block silences the *compile-time* diagnostic only — it
  does **not** suppress the run-time bounds/object-size check.

**`_View z_stream` count-group model** (the toolchain ships its own
`share/safe-c-types/zlib.h` that re-declares `z_stream` as `struct _View
z_stream_s` with explicit `__counted_by` pairs `(next_in, avail_in)`,
`(next_out, avail_out)`; it wins over both system and port `zlib.h`).
- The forged extent is **ignored after store**; the effective extent of a field
  is the count at the time of the last pointer store.
- A pointer store + adjacent count store is **atomic** (extent = new count, no
  check) **only** when the stored pointer carries a trust token: a forged view,
  a local array, or a `malloc` result. A **self-load** store (`p = p`, i.e.
  `PNG_ZS_REFRESH` / `_Set(p, n, p, x)`) is **not** atomic.
- A **standalone** count store of `C` requires `C` ≤ current extent (monotonic
  non-increase between pointer stores); on success extent = `C`. Count 0 always
  passes. NULL stores are always safe.
- **Loop consequence:** whenever the count must be set to a value that could
  exceed the current extent, re-store the pointer as a fresh forged pair in the
  same block — `zstream.next_in = forge_cbytes_off(base + offset, remaining);
  zstream.avail_in = avail;` — forging from a tracked base + offset, **not**
  from the loaded field (self-referential forges are rejected). zlib's internal
  `inflate`/`deflate` only ever *decrease* the counts, so they are safe.

**Front-end count-group pairing rules** (explicit `__counted_by` pairs).
- A forged pointer store must be paired with its count store **in the same
  branch/basic block** (per-branch pairing).
- "Multiple consecutive assignments to a dynamic count [pointer] must be
  simplified": the consecutiveness analysis spans **both** members — a
  `PNG_ZS_REFRESH` (self-assign) followed by any later assignment to the same
  member (even with the other member's stores between) is an error.
- The checker pairs a forged store with the count store **by matching the
  extent expression**: two separate macro recomputations fail; a single shared
  local used for both passes.

**Other hard-won rules.**
- **Pointer arithmetic on a plain (single-element-view) pointer is a compile
  error even inside `__unsafe`** ("pointer arithmetic on single pointer is out
  of bounds"). Workaround: forge a full view first, do the offset arithmetic on
  that trusted view, then forge the sub-view — `forge_bytes_off(p, off, n)` =
  `__unsafe_forge_bidi_indexable(T, forge_bytes(p, off+n) + off, n)`.
- **UBSan "object-size error"** on reading a function-pointer-array (or a
  pointer field of a malloc'd element reached through a large struct) when a
  conditional write to the same field is visible in the same function. Reading
  the field alone, or with no visible write, is fine. Workaround: read through a
  raw offset load (`png_malloc_fn_of` / `png_compbuf_next_of` /
  `png_read_filter_of` pattern).
- `__counted_by(N)` on a **function parameter** is a no-op in plain clang (so
  it can be used in shared code), but `N` must be ≤ the buffer extent the
  caller actually passes, or the hardened call traps (e.g. `optimize_cmf`
  touches only `data[0]`/`data[1]` → `__counted_by(2)`, not the larger
  `data_size`).
- `__null_terminated_to_indexable` returns a view that **excludes** the NUL
  byte — use `PNG_MEMCPY_TO(dst, s, strlen+1)` instead when the NUL must be
  copied.
- Multi-byte element forges go cleanly only through `void *` (or bytes) then a
  cast to the typed view; forging directly as `T *` (multi-byte) trips the
  runtime forge bounds check.
## Benchmark

`bench/bench.c`: per iteration, sequential decode (`png_read_image`) +
re-encode (`png_write_image`), re-opening the file each time. Links static
libs — plain `libpng` + stock zlib, or Safe C `libpng` + the Safe C zlib port
(`/Users/cristian/Projects/github/zlib`, branch `safe-c`). Objects built
`-O3 -DNDEBUG -arch arm64`. Medians of interleaved plain/Safe C runs (4–6
rounds each, 8 iters for the big images / 400 for pngtest) to control for
thermal/frequency drift; stable to ~1% across repeated runs.

| image | phase | plain (ms) | Safe C (ms) | ratio |
|---|---|---:|---:|---:|
| big-rgb (2000×2000 RGB8) | decode | 40.62 | 41.77 | **1.03×** |
| | encode | 335.70 | 446.95 | **1.33×** |
| | total | 376.42 | 488.72 | **1.30×** |
| big-ga16 (1000×1000 GA16) | decode | 18.89 | 19.27 | **1.02×** |
| | encode | 464.19 | 489.30 | **1.05×** |
| | total | 483.08 | 508.55 | **1.05×** |
| pngtest (91×69 interlaced RGBA) | decode | 0.17 | 0.18 | **1.06×** |
| | encode | 0.78 | 0.95 | **1.23×** |
| | total | 0.94 | 1.13 | **1.20×** |

Geometric mean over all phases/images: **≈1.13×**.

Caveats (read the numbers with these in mind):
- **ARM64 NEON is enabled** in libpng and in the Safe C zlib port (NEON
  adler32 and ARM CRC/PMULL). Other architecture-specific SIMD paths remain
  disabled under `__SAFE_C__` pending their own cursor-contract ports.
- The Safe C numbers include **per-access bounds-check overhead** on every
  hardened `memcpy`/`memset`/`fwrite` and on the `z_stream` count-group
  stores.
- **Decode** is now close to the stock build on the large images (about
  1.02–1.03×) because the NEON unfilter paths are active. Encoding remains
  more affected (about 1.05–1.33×), with the remaining difference dominated
  by Safe C's hardened memory operations and zlib's compression core.
