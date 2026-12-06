# Release notes

High-level, user-facing changes only. For the day-to-day detail, see
`docs/dev_log.md`.

## v1.1.0 (beta 1, on `develop`)

**Fast shadows on every backend.** The shadow under a filled rect, rounded
rect or circle is computed from the shape itself instead of blurring its
pixels: a few small masks, cached, and plain fills. It applies to any fill
with one alpha all over, drawn source-over with no blur style; anything else
keeps the previous path. Drawing a scene of shadowed shapes is 5 to 80 times
faster, depending on the backend and the scene: Skia since #34, Cairo,
Quartz 2D and Direct2D now (#35).

### Changes in results

* Those shadows are closer to a true Gaussian blur than before, so they look
  slightly different: within about half a level (of 255) on Cairo and one on
  Direct2D, where Direct2D's shadow effect was about 3 levels off. On Cairo,
  small blurs are sharper: the box blur could not go below a sigma of about
  1.6 pixels. On Quartz 2D they are within 5 to 10 levels of Core Graphics'
  own shadow, which cuts its Gaussian off at about two sigma.

### Fixes

* Skia: an image is drawn from one kept `SkImage` instead of a copy of its
  pixels on every draw. Writing to an image's pixels through a non-const
  image drops the kept one, so the next draw takes the new pixels.
* An SVG path string that does not start with a command is rejected instead
  of read with an uninitialized one. Found by the Clang analyzer.

## v1.0.2 (2026-10-27)

* Direct2D: a shadow is rendered through an offscreen bitmap the size of the
  shape it falls from, not of the whole window. Each shadowed draw used to
  allocate a window-sized texture, which grew to hundreds of MB once a window
  had been resized a few times. Contributed by Christopher Cook (#32).

## v1.0.1 (2026-10-18)

Fixes found by the sanitizer jobs and the other platforms right after 1.0.0:

* Quartz 2D: a gradient with no color stops paints nothing instead of building
  zero-length arrays, and a gradient the state replaces is released instead of
  leaked.
* Cairo: the shadow blur's NEON path no longer stores through an unaligned
  pointer (undefined behavior, seen on Linux arm64).
* Docs: a Reference overview page, no duplicate top entry in the nav, and the
  nav's expand and collapse button.

## v1.0.0 (2026-10-18)

**The first versioned release.** Five backends (Quartz 2D, Direct2D, Skia,
Cairo and recording), each platform's native one by default, prebuilt Skia and
Cairo bundles, HarfBuzz text shaping on every backend, and the
[documentation](https://cycfi.github.io/artist/artist/v1.0/index.html) for the
whole API.

## Before 1.0

* 1 Jun 2026: All 15/15 Skia tests pass: fixed a Porter-Duff composite ops regression introduced by the m148 upgrade (`offscreen_image` now uses `SkSurfaces::Raster` instead of `SkPictureRecorder`; `drawPicture` with blend-mode paint is broken for Porter-Duff ops in m148). CI vcpkg builds now use the GitHub Actions binary cache (`x-gha`) for fast warm runs.
* 31 May 2026: Skia backend upgraded to m148 via vcpkg, replacing hand-managed prebuilt binaries; vcpkg added as a git submodule at `lib/external/vcpkg/`. Cairo Windows support wired up through the same vcpkg submodule. CI now runs the Cairo backend on Ubuntu, macOS, and Windows.
* 31 May 2026: Cairo backend gains HarfBuzz text shaping: OpenType ligatures, kerning, and correct complex-text advances for `fill_text`, `stroke_text`, `measure_text`, and `text_layout`.
* 30 May 2026: Cairo backend fully integrated: drop-shadow support, live window hosts on macOS, Linux, and Windows; visual test suite with CI on Ubuntu and Windows.
