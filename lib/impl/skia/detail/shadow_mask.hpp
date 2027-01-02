/*=============================================================================
   Copyright (c) 2016-2026 Joel de Guzman

   Distributed under the MIT License [ https://opensource.org/licenses/MIT ]
=============================================================================*/
#if !defined(ARTIST_SKIA_SHADOW_MASK_JANUARY_1_2027)
#define ARTIST_SKIA_SHADOW_MASK_JANUARY_1_2027

#include <SkCanvas.h>
#include <SkPaint.h>
#include <SkRRect.h>

namespace cycfi::artist::detail
{
   // Draws a rounded rectangle blurred by sigma (in the canvas's local
   // space) in the paint's color, from a kept mask of the whole blurred
   // shape, and returns true.
   //
   // Skia's GPU backend blurs a rounded rectangle directly only if its
   // corners are exactly circular once transformed, which a scale often
   // undoes by a rounding error, and if it has room for the blur.
   // Otherwise, when less than half of the shape is inside the clip, it
   // draws and blurs the clipped part in passes at each draw, which is
   // what a view that refreshes small areas over a shadow asks for at
   // every paint.
   //
   // Returns false, having drawn nothing, when it does not apply: a canvas
   // that is not on the GPU, a transform other than a scale and a
   // translation, a shape Skia blurs directly, or a mask too large to keep.
   bool draw_shadow_mask(
      SkCanvas* cnv, SkRRect const& rrect
    , SkScalar sigma, SkPaint const& paint);
}

#endif
