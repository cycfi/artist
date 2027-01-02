/*=============================================================================
   Copyright (c) 2016-2026 Joel de Guzman

   Distributed under the MIT License [ https://opensource.org/licenses/MIT ]
=============================================================================*/
#include "shadow_mask.hpp"

#include <SkBitmap.h>
#include <SkBlurTypes.h>
#include <SkImage.h>
#include <SkImageInfo.h>
#include <SkMaskFilter.h>
#include <SkMatrix.h>
#include <SkSamplingOptions.h>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <unordered_map>

namespace cycfi::artist::detail
{
   namespace
   {
      // What a mask depends on, in device space, in 1/256 of a pixel: the
      // size, the eight radii, sigma, where the shape starts within its
      // first pixel, and whether it is antialiased. See note 1.
      using mask_key = std::array<std::int32_t, 14>;

      struct mask_key_hash
      {
         std::size_t operator()(mask_key const& key) const
         {
            std::size_t h = 0;
            for (auto v : key)
            {
               h ^= std::hash<std::int32_t>{}(v)
                  + 0x9e3779b9 + (h << 6) + (h >> 2);
            }
            return h;
         }
      };

      /////////////////////////////////////////////////////////////////////////
      // Masks already made. Like Artist's other caches, it empties itself
      // when it grows past its limit, and is never destroyed: a mask's
      // texture is let go by a GPU context that may already be gone during
      // static destruction.
      /////////////////////////////////////////////////////////////////////////
      class mask_cache
      {
      public:

         // See note 2.
         static constexpr std::size_t max_bytes = 8 << 20;
         static constexpr std::size_t max_mask_bytes = 1 << 20;

                              template <typename Make>
         sk_sp<SkImage>       get(mask_key const& key, Make&& make);

      private:

         using map_type =
            std::unordered_map<mask_key, sk_sp<SkImage>, mask_key_hash>;

         std::mutex           _mutex;
         map_type             _map;
         std::size_t          _bytes = 0;
      };

      template <typename Make>
      sk_sp<SkImage> mask_cache::get(mask_key const& key, Make&& make)
      {
         std::lock_guard<std::mutex> lock(_mutex);
         if (auto i = _map.find(key); i != _map.end())
            return i->second;

         auto mask = make();
         if (!mask)
            return nullptr;

         auto const bytes = std::size_t(mask->width()) * mask->height();
         if (_bytes + bytes > max_bytes)
         {
            _map.clear();
            _bytes = 0;
         }
         _bytes += bytes;
         _map.emplace(key, mask);
         return mask;
      }

      mask_cache& get_mask_cache()
      {
         static auto* cache = new mask_cache;
         return *cache;
      }

      // Notes
      //
      // 1. 1/256 of a pixel is the step Skia itself allows between masks
      //    it reuses. Positions that differ by whole pixels share a mask.
      //
      // 2. A mask is a byte a pixel. One megabyte holds the shadow of a
      //    panel 1000 by 1000 pixels, or of a strip as tall as a 4K
      //    screen and 400 wide; a larger shape is left to Skia. Eight
      //    megabytes hold the panels of a window in several sizes.

      // True if Skia's GPU backend blurs the shape directly: a rectangle
      // or an ellipse, or a rounded rectangle with one circular radius and
      // room for the blur between its corners, which it draws from a small
      // mask of the corners that it keeps. This is Skia's own test (in
      // GrBlurUtils); where the two disagree the picture is the same, and
      // only time is lost.
      bool blurs_directly(SkRRect const& dev, float sigma)
      {
         if (dev.isRect() || dev.isOval())
            return true;

         auto const radii = dev.getSimpleRadii();
         if (!dev.isSimple() || std::abs(radii.fX - radii.fY) > 1.0f / 4096)
            return false;

         auto const blur = 3 * std::ceil(sigma - 1 / 6.0f);
         auto const inset = std::ceil(radii.fX) + blur;
         auto const& b = dev.getBounds();
         return b.fLeft + inset < b.fRight - inset
            && b.fTop + inset < b.fBottom - inset;
      }

      std::int32_t fixed(float v)
      {
         return std::int32_t(std::lround(v * 256));
      }

      mask_key key_of(SkRRect const& dev, float sigma, bool antialias)
      {
         auto const& b = dev.getBounds();
         mask_key key;
         std::size_t n = 0;
         key[n++] = fixed(b.width());
         key[n++] = fixed(b.height());

         for (auto corner : {SkRRect::kUpperLeft_Corner
            , SkRRect::kUpperRight_Corner, SkRRect::kLowerRight_Corner
            , SkRRect::kLowerLeft_Corner})
         {
            key[n++] = fixed(dev.radii(corner).fX);
            key[n++] = fixed(dev.radii(corner).fY);
         }

         key[n++] = fixed(sigma);
         key[n++] = fixed(b.fLeft - std::floor(b.fLeft));
         key[n++] = fixed(b.fTop - std::floor(b.fTop));
         key[n++] = antialias;
         return key;
      }

      // The blurred shape, drawn with (left, top) of the device at the
      // mask's origin.
      sk_sp<SkImage> make_mask(
         SkRRect const& dev, float sigma, bool antialias
       , int left, int top, int width, int height)
      {
         SkBitmap bitmap;
         if (!bitmap.tryAllocPixels(SkImageInfo::MakeA8(width, height)))
            return nullptr;
         bitmap.eraseColor(SK_ColorTRANSPARENT);

         SkPaint paint;
         paint.setAntiAlias(antialias);
         paint.setMaskFilter(
            SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, sigma, false));

         SkCanvas cnv{bitmap};
         cnv.drawRRect(dev.makeOffset(-left, -top), paint);

         bitmap.setImmutable();
         return SkImages::RasterFromBitmap(bitmap);
      }
   }

   bool draw_shadow_mask(
      SkCanvas* cnv, SkRRect const& rrect
    , SkScalar sigma, SkPaint const& paint)
   {
      if (!cnv->recordingContext() || !(sigma > 0))
         return false;

      auto const matrix = cnv->getTotalMatrix();
      auto const scale = matrix.getScaleX();
      if (!matrix.isScaleTranslate() || scale <= 0
         || std::abs(matrix.getScaleY() - scale) > 1e-3f * scale)
         return false;

      auto const dev = rrect.transform(matrix);
      auto const dev_sigma = sigma * scale;
      if (!dev || blurs_directly(*dev, dev_sigma))
         return false;

      // Past three sigmas a Gaussian adds less than a level of 255.
      auto const& b = dev->getBounds();
      auto const pad = std::ceil(3 * dev_sigma) + 1;
      auto const left = std::floor(b.fLeft) - pad;
      auto const top = std::floor(b.fTop) - pad;
      auto const width = std::ceil(b.fRight) + pad - left;
      auto const height = std::ceil(b.fBottom) + pad - top;
      if (!(width * height <= mask_cache::max_mask_bytes))
         return false;

      bool const antialias = paint.isAntiAlias();
      auto mask = get_mask_cache().get(
         key_of(*dev, dev_sigma, antialias)
       , [&]
         {
            return make_mask(*dev, dev_sigma, antialias
             , int(left), int(top), int(width), int(height));
         }
      );
      if (!mask)
         return false;

      // An alpha-only image is drawn in the paint's color.
      SkPaint color;
      color.setColor4f(paint.getColor4f());
      cnv->save();
      cnv->resetMatrix();
      cnv->drawImage(mask.get(), left, top, SkSamplingOptions{}, &color);
      cnv->restore();
      return true;
   }
}
