# Artist development log

Newest first. Each entry records what landed on a branch, with the detail that
would otherwise have lived in commit bodies (commit messages are kept to a
single subject line). Hashes are the post-rewrite short hashes on the branch
named in the heading.

## 2027-01-02 -- develop squashed into three commits (develop)

**TL;DR:** The 20 commits of the drawing sprint and its fixes (1e07bb4c to
de6cff6a) are squashed into three, with this log; the tree is the same.
Elements' lib/artist pin moves to this commit.

- `24dca3a0` Skia: the fallback fonts, the kept shadow masks and laid-out
  text, the canvas_layer fix (B9), and the test GPU context released at the
  end of a run (B12).
- `7e4cc950` Direct2D: the kept image bitmaps, gradients, text layouts and
  fonts.
- `0823e243` Direct2D fixes: B4, B6, B7, B8, and thin strokes in a shrunk
  canvas_layer (B10).
- The Skia mipmap shrink (B11) and its revert cancel out and are gone.

## 2027-01-02 -- Skia test GPU context released (develop)

**TL;DR:** A Debug Skia run of artist_test on the Mac no longer aborts at
exit after every test passes.

- `24dca3a0` The Metal GrDirectContext that `test::gpu_surface` keeps for
  the run was never destroyed, and Debug Skia's resource tracker trapped
  at static destruction. A Catch listener now calls
  `releaseResourcesAndAbandonContext()` when the run ends; the context is
  made on first use. Test helper only. Mac Skia Debug: before, 6/7 ctest
  (artist_test trapped after 205 of 205 cases passed); after, 7/7. Quartz
  7/7. KB artist bug B12.

## 2027-01-02 -- thin strokes in a shrunk canvas_layer (develop)

**TL;DR:** A canvas_layer drawn at less than half its size no longer loses
thin strokes on Direct2D. Ascend's preview, a console drawn into a
full-size layer and shrunk, read "FX 1" as "CX 1".

- `0823e243` Direct2D drew a shrunk layer with plain linear filtering, which
  reads only the four nearest pixels. A layer drawn smaller than its pixels
  is now drawn with `D2D1_INTERPOLATION_MODE_MULTI_SAMPLE_LINEAR` through
  `ID2D1DeviceContext`; drawn pixel for pixel or larger, or with no device
  context, it is drawn as before (multi-sample softens a 1:1 draw). Test
  "canvas_layer: thin lines survive a layer drawn small": 36 one pixel lines
  drawn at 0.45; 11 were lost before, none after. KB artist bug B10.
- Skia lost the same 11 lines (linear filtering, no mipmaps). Drawing
  the shrunk layer through a mipmap kept them, but it was dropped by Joel's
  choice: in Ascend on the Mac it cost 1 to 2 points of the DAW's main
  thread (3 to 4 counting all threads but audio), and at 2x the preview's
  text was fine without it. Thin strokes may drop out of a layer drawn at
  less than half its size on a 1x screen; the thin-line test reports that
  on Skia without failing. KB artist bug B11, open.

Tested: Mac Skia and Quartz 7/7; Windows laptop Skia 204 cases and
Direct2D 203 cases, all passing.

## 2027-01-01 -- drawing speedups for Skia and Direct2D, five fixes (develop)

**TL;DR:** The drawing sprint's Artist changes: Skia and Direct2D keep what
they built (shadow masks, laid-out text, image bitmaps, gradients, fonts)
for the next draw, and five bugs are fixed. With Elements' side, Ascend's
console went from 12.05% to 4.22% of a core on the Mac (Skia), and from
11.0/20.3% to 7.5/12.2% on Windows (Direct2D, preview alone and with the
console).

- `24dca3a0` With Skia, a character the font has no glyph for showed as an
  empty box. Such text is laid out in runs, each in the font asked for or in
  one the system finds with the character, as Quartz 2D and Direct2D do; the
  fonts found are kept (`detail/text_blob.hpp`). Text the font has all of is
  drawn and measured as before. KB artist bug B5. No test: the fallback
  depends on the fonts installed.
- `24dca3a0` On the GPU, a shadow's blurred mask is kept and drawn again for a
  shadow of the same shape (size, corners, blur and scale). Test "Skia: a
  kept shadow mask is its shape's own" compares each shadow on a Metal
  surface with the same shadow on a raster one; it fails if the key drops
  the width. New test helper `test/detail/skia_gpu.mm`. Shadows may differ
  from before by 1 to 3 levels, accepted.
- `24dca3a0` Skia keeps laid-out text, keyed by the font and the text. Test
  "canvas text: a text drawn again follows its font" fails when the key
  leaves out the font.
- `7e4cc950` A Direct2D image keeps its bitmap for each device, made again
  only when its pixels change. Test "Image: a change shows on each of two
  targets".
- `7e4cc950` Direct2D gradient stop collections and brushes live in the
  context, not in each canvas, so successive canvases reuse them. Test
  "canvas gradients: canvases one after another on a context".
- `7e4cc950` Direct2D text layouts are kept, keyed by the text format, the
  thread and the text, in two halves of 256: when one fills, the older is
  dropped. Test "canvas text: more texts than a backend keeps".
- `7e4cc950` A font's copies share its DirectWrite format, counted. Test
  "canvas text: a copy of a font lasts past the font".
- `24dca3a0` With Skia, a canvas_layer whose size was not whole pixels was
  stretched and its edges blurred. Its pixels are now rounded up and only the
  covered part is drawn. KB artist bug B9; tested by the Direct2D case below.
- `0823e243` With Direct2D, such a layer got two slightly different DPIs and
  lost the fast shadows. Its DPI is now exactly 96 times its scale, and only
  the covered part of its bitmap is drawn. KB artist bug B4, with its test
  "a layer whose size is not whole pixels" and a bench (76 ms to 11 ms).
- `0823e243` Text drawn into a Direct2D offscreen image after its pixels were
  read was lost: the draw was not resumed. KB artist bug B8, with its test.
- `0823e243` A Direct2D fill and stroke with the same gradient stops shared
  one brush, so one took the other's points. KB artist bug B7, with its test.
- `0823e243` A Direct2D offscreen image's text took the machine's ClearType
  tuning, so four goldens failed on a laptop tuned away from Windows'
  defaults. An offscreen image now sets the default DirectWrite rendering
  params; text on screen keeps the machine's settings. KB artist bug B6.
- Tested: the suite on the Mac with Quartz 2D and Skia, and on the Windows
  laptop with Direct2D and Skia (clang-cl cross builds), all passing.

## 2026-12-30 -- macOS CI on a local Mac, libunibreak 8.0.1 (develop)

**TL;DR:** develop's macOS CI moves from GitHub, which is short of macOS
runners, to a nightly script on a Mac, as Intel and ARM builds. Its first
trial found a UBSan error in libunibreak on Intel, fixed by moving to 8.0.1.

- `46fac504` Configure fetches a submodule only when it has no `.git`. It looked
  for a `CMakeLists.txt`, which libunibreak lacks, so every configure undid
  a submodule move not yet committed (KB artist bug B3).
- `65a64e1e` libunibreak goes from 5.0 to 8.0.1. The old one called its UTF-32
  reader through a mismatched function type, which stopped the Intel
  sanitizer builds (KB artist bug B2). `eastasianwidthdef.c` is new to the
  build.
- `.github/scripts/local_macos.py` builds the tip of develop and records
  each result as a commit status, which the build grid reads. Sanitize runs
  on Mondays. On GitHub, the macOS build jobs remain for pull requests and
  manual runs, the macOS bundles for manual runs only, and the macOS
  Sanitize jobs are gone.
- Tested: the suite on ARM with Quartz 2D, Cairo and Skia, and on Intel
  with Quartz 2D under ASan and UBSan.

## 2026-12-28 -- prebuilt bundle downloads retry (develop)

**TL;DR:** A prebuilt Skia or Cairo bundle download that breaks off, or
arrives failing its checksum, is tried again, up to 3 times, instead of
failing the configure. Found when one job of Elements' scheduled Sanitize
run lost the Skia bundle 3 s into its download (KB artist bug B1).

- `cmake/PrebuiltBundle.cmake`: `_artist_download` retries a transfer that
  fails on the way (a dropped connection, a partial file), 2 s apart. An
  HTTP error, such as a missing pointer file, is an answer and is not
  retried. A bundle that fails its checksum is fetched again.
- The older `.sha256` is asked for only when the server answered without a
  usable pointer, so an offline configure checks once, about 4 s, before it
  uses the local copy.
- Tested against a local server that cuts the first transfer off at 5%,
  corrupts the first bundle, has no pointer, or always cuts off; offline
  with and without a local copy; and a fresh fetch of the real arm64-osx
  Cairo bundle.

## 2026-12-07 -- 1.1 beta 1 (develop; tagged v1.1.0-beta.1)

**TL;DR:** develop becomes the 1.1 beta: the docs publish at `/v1.1/`,
labelled `v1.1-beta.1`, and NEWS.md has the release's entry. Master stays
on 1.0.2 until 1.1.0.

- Per the release procedure: `docs/antora.yml` goes to `version: v1.1` with
  `prerelease: -beta.1`, the README's doc links move from `/v1.0/` to
  `/v1.1/`, and its status line says 1.1 is in beta.
- NEWS.md's entry was written from `git diff v1.0.2 develop` over the
  public headers and CMake. No public API is new (the shadow core is under
  `artist/detail/`), so nothing is flagged unstable. The shadows' slightly
  different pixels are listed as changes in results.
- Issue #35 is closed.

## 2026-11-25 -- shape shadows on Cairo, Quartz 2D and Direct2D (develop)

**TL;DR:** The shadow under a filled rect, rounded rect or circle is now
computed from the shape on Cairo, Quartz 2D and Direct2D, as PR #34 does on
Skia (issue #35). At scale 1, a scene of 150 shadowed shapes draws in 2 to
6 ms a frame instead of 14 to 67, within a level of a true Gaussian.

- `b4fc91c`, `3d4d135` A shared core (`artist/detail/analytic_shadow.hpp`)
  gives the blurred coverage of the shape in closed form, cut into a mask
  per corner, one line across each side and a plain middle, with the masks
  cached. It applies to a path that is one such shape, upright or turned a
  quarter, filled with one alpha all over, source-over, with no blur
  style; anything else keeps the previous path. Cairo draws the corners
  through A8 masks and stretches each side's line: a gradient there goes
  through pixman's slow general path. A cairo-quartz window cannot
  composite an A8 mask, so a surface that is not an image gets colored
  bitmaps. Under an opaque fill, what the shape hides is not drawn. 150
  shapes: 13.9 to 2.4 ms at scale 1, 44.3 to 4.6 at scale 2.
- `f7491b1` Quartz 2D draws each piece as a cached image in the shadow's
  color, pixel for pixel, the sides as tiles, and fills the shape with
  Quartz's own shadow off. `CGContextSetShadow` cost 0.4 to 2 ms a shape.
  150 shapes: 66.9 to 2.7 ms at scale 1, 413 to 5.2 at scale 2.
- `1792971` Direct2D draws the masks as A8 bitmaps through
  `FillOpacityMask`, kept per device. 150 shapes at scale 1: 41.9 to
  1.9 ms on a GPU window target, 50.0 to 6.2 on an offscreen image, which
  is software. Its shadow effect was 3 to 28 levels off a true Gaussian,
  the most at small blurs, so those look slightly different now.
- `b06b4a0` The new rendering test (`test/shadow_test.cpp`) holds a shape's
  shadow to that of the same outline built from segments. On the Direct2D
  CI runner one pixel differed on a circle's antialiased fill edge:
  Direct2D draws its circle primitive and a circle built from arcs
  slightly differently. The test now strokes the same outline over the
  fill's edge in both images, so only the shadows are compared.

Verified on macOS arm64 (Cairo, Quartz 2D, Skia) and Windows 10 x64
(Direct2D): the suites pass with all 23 goldens unchanged, and CI is green
on `b06b4a0`. The Mac timings were taken with the machine in use. Cairo
was not timed on Linux or Windows.

## 2026-10-27 -- 1.0.2 hotfix (develop; released as tag v1.0.2)

**TL;DR:** The Direct2D shadow offscreen is sized to the shape, not the
render target. Landed here as `7bcfa12` and was cherry-picked onto a
scratch branch from `v1.0.1`, tagged `v1.0.2` (`d64fe84`); master follows
the tag.

- `7bcfa12` (PR #32, Christopher Cook) `apply_blur` now uses the bounds
  `fill()` and `stroke()` pass in: the offscreen covers the shape's device
  bounds, cut to what can reach the target, instead of a target-sized
  texture per shadow, which Direct2D pools per size (hundreds of MB after
  a few window resizes). Verified on Windows arm64 (Direct2D): 6 suites,
  190 cases, 23 goldens with 0 differing pixels. GitHub could not merge
  the PR, its branch being on master's separate 1.0.x history, so it was
  cherry-picked with its author kept.

## 2026-10-18 -- 1.0.1 hotfixes (develop; released as tag v1.0.1)

**TL;DR:** The 1.0.1 fixes landed here first and were cherry-picked onto a
scratch branch from `v1.0.0`, tagged `v1.0.1` (`528ad5f`); master follows the tag.

- `ff0da35`, `8dc97d4` Quartz 2D: a gradient with no stops makes no
  gradient; a replaced gradient is released (RAII holder in the state).
- `d352493` Cairo: the NEON blur copies its four bytes instead of storing
  through an unaligned `uint32_t*` (UBSan, Linux arm64).
- `8895fe3`, `6b00b7a` Docs: a Reference page, no duplicate nav entry, the
  nav's expand and collapse button.
- `531d327` README and NEWS.md in Q's layout.

## 2026-10-18 -- macOS x64 goldens, Quartz 2D minimum (develop)

**TL;DR:** The Intel Mac clean room passes; its stale x64 `code_*` goldens are
refreshed, and Quartz 2D goldens are compared only on macOS 26 or newer.

- `54b0a95` The macOS x64 `code_*` snapshots were stale, as on the other
  platforms. The new ones are rendered under Rosetta on the M2 (macOS
  26), as the other x64 goldens are, and pass there and, for Skia and
  Cairo, on the Intel Mac.
- `bdb7c02` On the Intel Mac (macOS 12, the last it runs), Quartz 2D text
  differs by 4 to 28 pixels: CoreText rasterizes glyphs a shade
  differently. Quartz 2D goldens hold only on the macOS they are made on,
  that of CI's macos-latest (26.6.2), so on an older macOS the comparison
  is skipped with a message. Skia and Cairo, with their own font stack,
  are compared everywhere. Verified on macOS 26 (all 23 goldens
  compared); the skip itself is not yet run on an older macOS.

The Intel Mac clean room of develop `8711a42`: every backend builds with
examples, and the x64-osx Skia and Cairo bundles work on Intel hardware.

## 2026-10-18 -- golden matcher, Windows arm64 (develop)

**TL;DR:** The golden comparison is now pixelmatch over white and black, which
sees alpha; it found 53 stale goldens, now refreshed. Windows arm64 builds
Direct2D, Cairo and recording; Skia is left out there.

- `4f650ed` Each example copied the prebuilt bundle's DLLs into the shared
  `examples/` directory, and parallel links collided (seen with the
  arm64-windows Cairo bundle, the first DLL bundle in use). One target
  copies them, and every example depends on it.
- `637ee5f` vcpkg's Skia has no `gl` on Windows arm64, and the Windows Skia
  hosts draw through OpenGL. The arm64-windows Skia bundle job is gone,
  `SkiaPrebuilt.cmake` stops with a clear message, and the setup page says
  Windows arm64 uses Direct2D or Cairo.
- `c6c1af7` The CIEDE2000 comparison dropped alpha and judged tiles by
  their mean, so a moved black shadow and a few wrong pixels passed, while
  3/255 of blur rounding on arm64 failed a dark tile. The new comparison:
  a pixel differs when its YIQ difference passes 0.05 over white or over
  black and it is not an anti-aliased edge in either image; no differing
  pixel is allowed. 0.05 is the tightest with no false failures across
  every backend on macOS arm64, Linux x64 and arm64, and Windows x64 and
  arm64 (0.03 fails text on Linux arm64). `golden_test.cpp` checks it
  against deliberate changes, and fails if the threshold is loosened or
  alpha ignored.
- `e385dfa` Stale goldens the old comparison passed: `drop_shadow` for Skia
  (macOS, Linux, Windows), Quartz 2D and Direct2D, whose shadows had moved
  or changed width since, and the six `code_*` snapshots on every backend,
  which now show the top of one more line at the bottom edge. Today's
  renders agree across backends. The macOS x64 `code_*` goldens are not yet
  rechecked.

All suites pass, examples built, on the five platforms above.

## 2026-10-18 -- clean-room build fixes (develop)

**TL;DR:** Clean-room builds of develop `cb048b3` from a fresh clone found two
CMake bugs, and Windows on arm64 had no prebuilt bundles; all three are
addressed.

- `a689533` The examples looked for GTK3 in `/usr/lib/x86_64-linux-gnu`
  alone, so every backend failed to configure on arm64 Linux. They now use
  the compiler's multiarch directory (`CMAKE_LIBRARY_ARCHITECTURE`).
- `180bdf0` With the recording backend, the Linux and Windows examples took
  the Skia host and failed to compile. The examples are skipped with the
  recording backend, which draws nothing.
- `e6bdbae` The Skia and Cairo bundle jobs build `arm64-windows` on a
  `windows-11-arm` runner, choosing the MSVC tools by runner architecture.

Results (6 test suites each): macOS arm64 Quartz 2D, Skia, Cairo and
recording pass; Windows x64 Direct2D, Skia and Cairo pass, recording with
`180bdf0`; Linux x64 Cairo and Skia pass, recording with `180bdf0`; Linux
arm64 configures with `a689533`, and Cairo and Skia fail only the Tauri
golden, by at most 3/255 along blurred edges (the goldens are x64);
Windows arm64 Direct2D passes, and Skia, Cairo and recording wait on the
new bundles. Intel macOS not yet run.

## 2026-10-17 -- Skia image downscale (develop)

**TL;DR:** Skia now filters a large image downscale through mipmaps instead
of aliasing (elements#389).

- `836d7d9` Skia drew images with linear sampling under the strict source
  rect constraint, and Skia drops mipmaps under that constraint, so each
  output pixel read only the 2x2 source pixels nearest it. Drawing the
  whole image now uses the fast constraint with linear mipmaps; a partial
  source keeps the strict constraint, so it never samples past src. Skia
  builds the mipmaps itself, raster and GPU. Measured with a 640x640 noise
  image scaled to 1/16: output standard deviation 37.3 before, 4.5 after,
  against about 4.6 for an ideal box filter. Artist's Skia suite passes on
  macOS. Quartz 2D was not measured.

## 2026-06-14 -- master hotfixes

**TL;DR:** Small master-only fixes on top of the develop features README pass:
a portable Windows MSVC build and a docs-only CI skip.

- `fe3ef80` ci: fix Windows MSVC build -- use vswhere to locate Visual Studio
  instead of a hardcoded path; also widen .gitignore to cover `build-*/`,
  `vcpkg_installed/`, `docs/`, `ai/`.
- `38e9784` ci: skip build for docs-only changes (same as develop `391614f`).
- `d4a1a3e` README updated to describe the develop-branch features.

## 2026-06-13 -- CI: skip docs-only builds (develop `391614f`)

**TL;DR:** A push that touches only documentation no longer triggers a full
platform build matrix.

## 2026-06-07 -- native Linux hosts, resizable example hosts, and the CI examples/smoke matrix

**TL;DR:** Artist gains native Wayland and X11 hosts (no GTK dependency), all
example hosts across macOS/Linux/Windows become resizable and responsive, and CI
now builds the examples and smoke-tests every backend/platform/host combination.
The `artist_2026_skia_upgrade` branch was merged in to bring the Windows
resizable hosts onto develop.

Native Linux hosts (merged at `0d23f7a`):
- `77eef42` native Wayland host for Cairo (wl_shm double buffering) and Skia
  (EGL/GL via wl_egl_window + Ganesh). HiDPI at any fractional scale via
  `wp_fractional_scale_v1` + `wp_viewport`; 60fps frame-callback loop. libdecor
  is used for client-side decorations to avoid a libpng symbol clash with GDK's
  cairo plugin (static-lib symbol hiding applied for safety). Selectable with
  `ARTIST_LINUX_HOST=wayland`.
- `3d8f895` reorganize hosts under `host/linux/{gtk3,wayland,x11}/`; add a native
  X11 host (Cairo + Skia) on Xlib + EGL/GL, HiDPI read from `Xft.dpi`.
  `ARTIST_LINUX_HOST` selects the backend (default gtk3).
- `3a3d37e` all six Linux hosts (gtk3/wayland/x11 x cairo/skia) support live
  resize with coalesced surface recreation. `wp_viewport_set_destination`
  replaces the integer-only `wl_surface_set_buffer_scale` (which misrepresents
  fractional scales, causing overflow on Skia and a black screen on Cairo). Fixed
  a Wayland Cairo animation stall: the initial configure left the shm buffer
  busy, so a bare `wl_surface_commit` now arms the first frame callback instead of
  a no-op render.
- `b52248e` fix a GTK3+Skia pkg-config conflict: vcpkg injects harfbuzz 14.x into
  `PKG_CONFIG_PATH` while Ubuntu's pango.pc pins an exact system harfbuzz, so the
  gtk3 check fails; temporarily override `PKG_CONFIG_LIBDIR` to system-only paths
  around that check.
- `60edb44` remove dev instrumentation (`ARTIST_RESIZE_LOG/BENCH/DUMP_FRAME`);
  fix an X11 Cairo gray resize flash and a Wayland Skia startup flicker.

Resizable/responsive examples:
- `ab16dac` all macOS hosts (Quartz2D, Skia/Metal, Cairo) get resizable windows
  with live surface/layer recreation; add `scale_to_fit()` to app.hpp
  (letterboxed fixed-design scaling). Quartz2D `CGContextClipToRect` fixes
  `clip_extent()` reporting 32px too tall (AppKit included the title-bar strip).
- `7096f60` Windows hosts made resizable: skia_app (WGL) recreates the Skia
  surface on WM_SIZE; cairo_app repaints and sizes the offscreen buffer from
  `GetClientRect` (was `GetWindowRect`, overshooting by the title bar). Cairo had
  never built on Windows before this.
- `b5d2fdb` merge of `artist_2026_skia_upgrade` bringing the five Windows
  example/host files onto develop (skia/cairo hosts hardware-tested; composite_ops
  caches its static offscreen to fix Skia resize lag).

CI:
- `c0188f4` new build-linux-hosts job: all six host combos built with examples on,
  each binary run up to 3s under Xvfb (GTK3/X11) or headless weston (Wayland) to
  catch startup crashes. Would have caught both PR #27 issues (compile errors and
  the null `zxdg_decoration_manager_v1` segfault on GNOME).
- `484d670` enable examples build + smoke tests on every job (Skia, Cairo,
  Quartz2D) across platforms; a binary must exit 0 or be killed by timeout (124).
  Linux uses xvfb-run; Windows uses git-bash timeout.
- `ad63aac`, `6aef102`, `289f44e`, `59c0f31`, `2147144`, `2976f1d` iterative smoke
  fixes: macOS gtimeout (coreutils), xvfb-run subprocess function visibility,
  `set -e` firing on exit 124, `libfontconfig1-dev`, `composite_ops` global-image
  load ordering (moved to static locals so images load after `init_paths`),
  Mesa/llvmpipe software GL for headless Skia (Zink has no Vulkan driver), running
  from the binary's own directory so `resources/` resolves, vcpkg DLL PATH on
  Windows, and finally skipping the Windows Skia smoke (EGL/ANGLE needs a GPU).

## 2026-06-06 -- Antora docs site and text_layout header decoupling

**TL;DR:** A published Antora documentation site replaces the old Jekyll pages
(resolves #28, PR #31), and `text_layout.hpp` is made includable without a
graphics backend so the non-graphical engine tests build everywhere.

Docs:
- `965d765` bootstrap the Antora (AsciiDoc) site under `docs/`, mirroring q and
  elements (antora.yml, playbook, Cycfi supplemental-ui, Pages workflow). The
  setup guide is rewritten against vcpkg + CMake presets with the R2 Skia cache.
  Resolves #28 (CMake min is 3.21 not 3.7.2; VS 2022 required; Skia/Cairo/Quartz
  documented across the three platforms).
- `fbda2b5` merge PR #31. `7ae6a49` scope the playbook to develop (master has no
  `docs/` yet). `fa52d51` port backends/gallery/canvas/foundation pages from the
  old Jekyll site. `6d56ab1` point the README at the published Antora URLs.

text_layout header cleanup (arriving at the final clean form):
- `b8aff39` first made `draw` a member template so `text_layout.hpp` stayed
  backend-free, then `408a358` superseded it: the real blocker was that
  canvas/image/path only declared their `*_impl` under a backend macro, so the
  headers did not parse with no backend selected. Added an opaque `#else struct
  *_impl;` fallback so they are includable for declarations without a backend
  (impl held by pointer; drawing methods out-of-line). `draw` returns to a plain
  `draw(canvas&, point, color)`.
- `18df028` use `std::upper_bound` in `para_at_y` (matches `paragraph_index`).
- `541a8d9`, `c6d0ebd`, `91714a0`, `ecdecf7` declaration-hygiene: alias
  `break_enum` to keep names in the alignment column, move rationale out of the
  class body, align `operator=`, rename the template parameter `Layout` ->
  `TextRun` (the per-paragraph atomic shaped unit).

## 2026-06-05 -- rope-backed multi-paragraph text engine (elements #370) and text-layout correctness

**TL;DR:** A persistent rope buffer plus an incremental paragraph index makes
editing O(1) in document size instead of reshaping the whole document per
keystroke, and a cluster of cross-backend correctness fixes address ligatures,
trailing hard breaks, and CJK wrapping.

- `ef70b80` Rope-backed engine (squash of feature/text-engine-rope):
  - `rope<T>` (artist/rope.hpp): persistent, structurally-shared; O(log n)
    insert/erase/split, O(1) snapshot, leaf coalescing, chunked load/paste.
  - `paragraph_index`: incremental partition on hard `\n`.
  - `basic_text_layout` / `text_layout` (artist/text_layout.hpp): rope buffer +
    paragraph index + one shaped paragraph each; an edit reshapes only the touched
    paragraphs. `text_run` (artist/text_run.hpp) is the former single-paragraph
    text_layout. Also fixes a phantom blank line on wrap+hard-break and switches
    vertical accumulation to double across skia/cairo/quartz.
  - Tests (headless, per backend): rope/paragraph_index fuzz, real-backend layout
    equivalence + caret row hit-test, and two acid editing-session tests that
    reconstruct a novel-length prose doc and a source file edit-by-edit and assert
    byte-identical output. Green on skia/cairo/quartz x macOS/Linux/Windows.
- `4552432` open an empty line after a trailing hard break (#384): Skia/Quartz
  consumed the break but emitted no row for the empty line after it, so the caret
  could not land there (you had to press Return twice). Cairo already flushed a
  final row.
- `dab998f` don't keep a trailing newline glyph after a ligature (#384): the
  end-of-text-boundary guard also caught a hard break owning the last glyph, which
  must be consumed, not kept (it drew a .notdef box at the right edge). Restrict
  the guard to non-hard-break glyphs.
- `076087b` fix text disappearing when a string ends in a ligature (#384): Skia
  flushes the final line at the INDETERMINATE code point, but a trailing ligature
  puts the last glyph on an earlier code point so the marker was never visited and
  the whole line vanished. Treat the last buffer glyph as an end-of-text boundary
  too (mirrors Cairo).
- `3f10ff5` fix CJK dropped when wrapping (#430): the break code assumed the break
  opportunity was a consumable space and dropped the boundary glyph; for CJK each
  ideograph is its own break with nothing to consume, so the boundary glyph must
  stay. Skia also read one past the glyph array on the force-break path. Added a
  `consume` flag and a no-progress guard.

## 2026-06-04 -- cross-backend text/offset fixes

**TL;DR:** Two cross-backend consistency fixes: GTK+Cairo no longer clips the
top-left of every window, and `word_break` returns real Unicode word
segmentation on all backends.

- `71bac2c` GTK+Cairo content offset: Cairo used absolute
  device_to_user/user_to_device while Skia/Quartz compute them relative to the CTM
  captured at canvas construction. When a host hands the canvas a context whose
  CTM already encodes a base transform (GTK content-area offset), the whole view
  shifted and clipped. Capture the inverse initial CTM and compute relative to it;
  add a regression test.
- `4a16c0f` `word_break` returns the UAX-29 word table on all backends (Skia and
  Quartz2D had returned the line-break field), so double-click word selection
  handles contractions, decimals, grouping separators, and punctuation. Added a
  Word Selection test.

## 2026-06-02 -- Skia binary distribution, CI cache/matrix, harfbuzz interposition

**TL;DR:** Local builds default to a checksum-verified prebuilt Skia bundle from
R2 (no Skia compile), CI restructures around an R2 vcpkg binary cache and an
x86/arm matrix, and a GTK crash from static/dynamic harfbuzz interposition is
fixed by linking the system harfbuzz.

- `4811212` `cmake/SkiaPrebuilt.cmake`: on configure (no vcpkg toolchain), derive
  the os/arch triplet and download+verify+extract the prebuilt Skia bundle from
  `media.cycfi.com/skia-prebuilt/<ver>/<triplet>.tar.zst`, prepend it to
  `CMAKE_PREFIX_PATH`. Link-compatible across compiler versions (unlike vcpkg's
  ABI-exact cache); falls back to vcpkg.
- `674119e` gate the bundle on the local toolchain's compatibility class (Linux
  glibc >= 2.35, Windows MSVC v143, macOS deploy >= 11.0) with a clear "use the
  source preset" message; CMakePresets adds `prebuilt` (default) and `source`.
- `bc770b8`, `05b9b39`, `e497a8d`, `11a5053`, `9219d1f` CI cache/matrix: a shared
  cross-repo NuGet cache layered over x-gha, then an R2-only cache (http read +
  x-aws write) with an x64-windows/x64-linux/arm64-osx/arm64-linux Skia matrix
  mirroring elements; arm64-linux deferred pending an arm64 golden; Cairo's
  Windows vcpkg deps cached on R2.
- `f9db68d` Linux Skia: link the system harfbuzz. The `elseif(UNIX)` block linked
  vcpkg's static harfbuzz while GTK/Pango load the system one dynamically; symbol
  interposition routed Pango into the static 14.x copy and crashed on widget
  realize. Headless tests never load GTK so they passed, but Elements segfaulted
  on launch. Verified Elements now runs on Ubuntu 26.04 arm64.
- `238dea7` Cairo: use `cycfi::pi` instead of `M_PI` (undefined on MSVC without
  `_USE_MATH_DEFINES`), which broke the Windows Cairo build.
- `42f854b` setup-remote-dev doc: VMware Fusion procedure (real Wayland/GL vs
  OrbStack headless; arm64 harfbuzz requirement; Mesa-Zink notes) and the
  agent-over-SSH remote workflow. `392deff` move `ai/` notes to the private
  cycfi_ai_dev repo and gitignore local `ai/`.

## 2026-06-01 -- Skia m148 upgrade and Linux/Windows port

**TL;DR:** Skia is upgraded to milestone 148 via vcpkg and ported to Linux and
Windows, with a Win32 + WGL Ganesh example host and DirectWrite font matching.

- `6ff376d` upgrade Skia to m148 via vcpkg (macOS). `9460dfd` restructure CI into
  per-backend/platform jobs, wiring Cairo Windows via vcpkg. `9f2c3cb` switch
  vcpkg to the x-gha binary cache.
- `c696917` fix Skia composite ops by using a raster surface in
  `offscreen_image`. `6732725` update the Linux Skia tauri golden (m148 AA delta).
- `a23a262` port Skia to Linux via vcpkg. `06e6502` use system harfbuzz on Linux
  to avoid a static/dynamic conflict with GTK (precursor to `f9db68d`).
- `1c8f67d`, `7d5af13`, `109e50e` Windows Skia: C++20 build fixes, DirectWrite
  font manager, `SkPathBuilder`, DirectWrite font matching, goldens, and a
  Win32 + WGL Ganesh example host.
- `1972f1c` Cairo MSVC portability + Windows goldens. `d375f75`, `cd364e8`,
  `589d25f` port plan, cross-platform build/setup guide, and remaining-verification
  tracking.

## 2026-05-30 to 05-31 -- Cairo backend bring-up

**TL;DR:** A full Cairo backend lands across ten staged steps: paths, text and
fonts with HarfBuzz shaping, images, gradients, compositing, software Gaussian
shadows, HiDPI, and window hosts on all three platforms. macOS switches to a
Quartz cairo surface with CG-backed fonts, and the visual regression metric moves
from SSI to a tiled CIEDE2000 check.

Backend and stages:
- `b533032` initial Cairo build support; `a705857` visual smoke coverage
  (golden path, initial goldens, PNG dirty-surface crash, path clipping fill-rule,
  image clipping for unbounded operators).
- `89bd142` Stage 5 text/fonts: Fontconfig-resolved FreeType-backed Cairo scaled
  fonts, metrics/measure_text, word-wrapped `text_layout` with libunibreak.
- `ae91b80` Stages 6-7 images/pixels/gradients/compositing; fix lighter/darker
  ops to W3C semantics; extended blend-mode tests.
- `1aaeaa2` Stages 8-10 HiDPI + coordinate conversion, Cairo CI job, `make_image`
  pixel-buffer ctor, chessboard test moved into test/, Linux/Windows/macOS
  goldens.
- `714a28f` post-assimilation polish: Cairo path deep equality via
  `cairo_copy_path`, font_descr preserved across `text()` updates, hardened raw
  pixel access (flush before returning the pointer).
- `dacf6e9` Cairo window hosts for Linux/Windows/macOS (XCB/Win32 native
  surfaces; macOS CGBitmap blit).

Text shaping and shadows:
- `b52c215` HarfBuzz shaping: `shape_text` via `hb_buffer` + `hb_shape` with
  `hb_ot_font_set_funcs` (GSUB/kern/liga active); shaped advances feed
  measure_text so widths match; shaped glyph IDs/advances used in
  fill_text/stroke_text; `text_layout` reworked onto shaped runs (ligature
  clusters handled).
- `ddccf2d` `shadow_style` via a multi-pass box-blur Gaussian approximation
  (`approx_gaussian_blur_1ch`, SIMD inner loops), rendered at device resolution
  (scale-aware sigma); text/stroke shadows and glow; 4-pass blur fixes a clipped
  glow edge.
- `af63b49` cache shadow bitmaps in `canvas_state` to remove per-frame blur cost.

macOS Quartz optimization and font perf:
- `9a712af` port CG font face + `cairo_quartz_surface_create_for_cg_context` (no
  per-frame pixel-buffer copy); on macOS Quartz uses CG-backed faces (correct
  under isFlipped=YES), others use the FT scaled font. `308c439` a
  `cairo_move_to` before `cairo_show_glyphs` is required on Quartz or glyphs
  silently do not render.
- `2f20258` restore `HINT_METRICS_OFF` in non-macOS scaled-font creation (the
  Quartz pass had introduced a recording-surface path that inherited hint-metrics
  ON, rounding ascent/descent up one pixel on Linux).
- `9b13388` replace `FcFontMatch` (a full Fontconfig search on every
  `font(font_descr)`, dominating CPU) with a pre-enumerated font map + face cache
  keyed by `FC_FULLNAME`, matching the Skia/Elements strategy.
- `1c66f30` decouple the HarfBuzz face from the FreeType lifecycle: build the
  `hb_face_t` from a plain data blob (`hb_blob_create_from_file` +
  `hb_face_create`) so `hb_face_destroy` at exit frees only memory and never calls
  `FT_Done_Face` after the FreeType dylib has started teardown (was a SIGSEGV).

Quartz2D fixes and the test metric:
- `8a23d6a` Quartz2D `path::operator==` now compares `_fill_rule`
  (`CGPathEqualToPath` is geometry-only); `make_image` `pixels()` uses
  `initWithCGImage:` so CGImage-backed images expose bitmap data.
- `5ae2e62` replace the SSI visual-regression metric with CIEDE2000 (dE00,
  sRGB->LAB) plus a complexity-adaptive 32x32 tiled check (per-tile tolerance from
  local luminance variance).

## Direct2D backend (branch `direct2d-2026`, not yet merged to develop)

**TL;DR:** A native Windows Direct2D + DirectWrite + WIC backend, the Windows twin
of Quartz2D, dependency-free (system libs only, no Skia blob, no vcpkg). Complete
and CI-green on origin; rebased onto the rewritten develop and awaiting a PR.
(These commits carry today's committer date as an artifact of the rebase; the work
dates to 2026-06-07/08.)

- `ee6fbe5` port the reusable 2020 Direct2D core (context, geometry-generator
  path_impl, canvas paths/gradients/strokes/shadow) onto develop's `canvas_impl`
  seam; `ARTIST_DIRECT2D` CMake option links d2d1/dwrite/windowscodecs/dxgi/
  dxguid/ole32. Fills gaps vs 2020: real save/restore stack, lazy brushes rebuilt
  on device loss, full transforms, clear_rect, clip_extent.
- `934073e` WIC image (create/load/from-memory, save_png, premultiplied-BGRA
  pixels matching the golden comparator) and `offscreen_image`
  (`CreateWicBitmapRenderTarget`) so the canvas renders fully headless. Fixes the
  2020 branch's broken radial gradient mapping.
- `e43496c`, `736092e` DirectWrite font (font_impl, metrics, measure_text, dwrite
  factory) and canvas text (fill/stroke/measure, alignment).
- `6aaf58d` DirectWrite `text_run` engine: per-paragraph `IDWriteTextLayout`
  backing the shared engine; libunibreak breaks; u32<->u16 caret mapping;
  `current_matrix()` so text honors the transform; `/EHsc` enabled (a throw was
  fail-fasting `0xC0000409`).
- `3ce8fc9` caret_index honors the engine's top-based row contract (DirectWrite
  `HitTestPoint` is body-based, landing one row high); `3bdbb22` load bundled
  resource fonts via a custom `IDWriteFontCollection` (DirectWrite exposes only
  system fonts); `cbfba50` make `save_png` null-safe and create the parent dir
  (found via ASan; the full-novel editing test then passes at 9780 assertions).
- `4ea9657` `add_path` + a safe `path_impl` copy ctor (skip realized-geometry COM
  caches to avoid a double free); `523888f` clip()/clip(path) via PushLayer with a
  save/restore-nested layer stack.
- `40bd21a` working drop shadows: create the factory as `ID2D1Factory1` so the
  target can be Queried to `ID2D1DeviceContext` for effects; `apply_blur` now
  composites onto the main target. `850ff30` match Skia's blur (sigma = blur, not
  blur/2). `8885b3f` fix per-corner round-rect (no spurious edge from the origin;
  collapse a non-positive radius to a point).
- `dcce9d7` require MSVC v14.44+: the "shapes2 / Drawing2" spurious geometry in
  optimized builds was an MSVC v14.39 optimizer codegen bug, not UB (v14.44 and
  clang-cl 19 render byte-identically; Debug/ASan always clean). Gate with a
  FATAL_ERROR and re-enable IPO/LTO.
- `35970f5` all 24 `global_composite_operation` ops: the 11 Porter-Duff via
  `DrawImage` + `D2D1_COMPOSITE_MODE`, the 13 blend via `CLSID_D2D1Blend` over a
  `CopyFromRenderTarget` snapshot, confined to the primitive's device bounds. Also
  fix clip() to consume the current path (latent bug exposed by composite_test).
- `2340822` `path::operator==` via a structural op log; `0f05557` caret_index row
  mapping from `HitTestTextPosition`, npos below the last line, left-edge snap for
  zero-width line starts.
- `58ec5f5` seed `windows_golden/direct2d` (each render verified vs Skia);
  `artist_test` passes 27680 assertions across 29 cases. `401f011` add the
  Direct2D (Windows MSVC) CI job (system libs, headless via WARP, v14.44 gate).
- `a88f5b0`, `20e7335` per-monitor-v2 DPI + WM_DPICHANGED for the Direct2D host and
  the Cairo/Skia Windows hosts; `3ae6ca5` condensed-font family resolution and text
  drop-shadow/glow (re-seeded the typography golden).
