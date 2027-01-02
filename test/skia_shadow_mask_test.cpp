/*=============================================================================
   Copyright (c) 2016-2026 Joel de Guzman

   Distributed under the MIT License [ https://opensource.org/licenses/MIT ]

   On the GPU, Skia draws the shadow of a rounded rectangle that it does not
   blur directly from a mask Artist keeps, one for each size, corners, blur
   and place within a pixel. A shadow drawn from a kept mask must be the
   one its shape casts now, not one kept for another. Each case is drawn on
   the GPU right after a first shape that differs from it in one thing, and
   held to the same case drawn on the CPU, where no mask is kept.
=============================================================================*/
#include "test_support.hpp"

#if defined(ARTIST_SKIA) && defined(__APPLE__)
#include "detail/skia_gpu.hpp"
#include <SkCanvas.h>
#include <SkImageInfo.h>
#include <SkSurface.h>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace
{
   struct shadow_case
   {
      char const* what;
      rect        box;
      float       radius;
      float       blur;
      float       scale;
      color       c;
   };

   // A shadow under a white panel, too small for Skia to blur directly.
   void draw_case(SkSurface& surface, shadow_case const& s)
   {
      auto* sk = surface.getCanvas();
      sk->clear(SK_ColorTRANSPARENT);
      sk->save();
      {
         canvas cnv{sk};
         cnv.scale(s.scale, s.scale);
         cnv.shadow_style({3, 4}, s.blur, s.c);
         cnv.fill_style(colors::white);
         cnv.add_round_rect(s.box, s.radius);
         cnv.fill();
      }
      sk->restore();
   }

   std::vector<std::uint8_t> pixels_of(SkSurface& surface)
   {
      auto const info = SkImageInfo::MakeN32Premul(
         surface.width(), surface.height());
      std::vector<std::uint8_t> pixels(info.computeMinByteSize());
      surface.readPixels(info, pixels.data(), info.minRowBytes(), 0, 0);
      return pixels;
   }

   // The largest difference of a channel between a and b, of the width
   // given, in the shadow: outside the panel, whose edges the GPU and the
   // CPU antialias each their own way.
   int difference(
      std::vector<std::uint8_t> const& a, std::vector<std::uint8_t> const& b
    , int width, shadow_case const& s)
   {
      auto const panel = rect{
         s.box.left * s.scale - 2, s.box.top * s.scale - 2
       , s.box.right * s.scale + 2, s.box.bottom * s.scale + 2
      };
      int most = 0;
      for (std::size_t i = 0; i != a.size(); ++i)
      {
         auto const x = float(i / 4 % width) + 0.5f;
         auto const y = float(i / 4 / width) + 0.5f;
         if (!panel.includes({x, y}))
            most = std::max(most, std::abs(int(a[i]) - int(b[i])));
      }
      return most;
   }
}

TEST_CASE("Skia: a kept shadow mask is its shape's own", "[shadow][skia]")
{
   constexpr int width = 200;
   constexpr int height = 150;
   auto gpu = test::gpu_surface(width, height);
   if (!gpu)
   {
      WARN("No GPU: the kept shadow masks are not tested.");
      return;
   }
   auto cpu = SkSurfaces::Raster(
      SkImageInfo::MakeN32Premul(width, height));
   REQUIRE(cpu);

   auto const shade = rgba(0, 0, 0, 160);
   shadow_case const first{"first", {20, 20, 60, 50}, 8, 24, 1, shade};
   shadow_case const cases[] = {
      first
    , {"wider", {20, 20, 80, 50}, 8, 24, 1, shade}
    , {"taller", {20, 20, 60, 70}, 8, 24, 1, shade}
    , {"corners", {20, 20, 60, 50}, 14, 24, 1, shade}
    , {"blur", {20, 20, 60, 50}, 8, 32, 1, shade}
    , {"within a pixel", {20.5f, 20.25f, 60.5f, 50.25f}, 8, 24, 1, shade}
    , {"scale", {20, 20, 60, 50}, 8, 24, 1.5f, shade}
    , {"color", {20, 20, 60, 50}, 8, 24, 1, rgba(200, 0, 0, 200)}
   };

   for (auto const& s : cases)
   {
      INFO(s.what);
      draw_case(*gpu, first);
      draw_case(*gpu, s);
      draw_case(*cpu, s);
      CHECK(difference(pixels_of(*gpu), pixels_of(*cpu), width, s) <= 3);
   }
}
#endif
