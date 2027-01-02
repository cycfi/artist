/*=============================================================================
   Copyright (c) 2016-2023 Joel de Guzman

   Distributed under the MIT License [ https://opensource.org/licenses/MIT ]
=============================================================================*/
#include <infra/support.hpp>
#include <artist/canvas.hpp>
#include <artist/canvas_layer.hpp>
#include <artist/detail/font_cache.hpp>
#include <artist/detail/arc_sweep.hpp>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <stack>
#include <string_view>
#include "opaque.hpp"
#include "detail/shadow_mask.hpp"
#include "detail/text_blob.hpp"

#include <SkBitmap.h>
#include <SkColorSpace.h>
#include <SkData.h>
#include <SkImage.h>
#include <SkPicture.h>
#include <SkPixelRef.h>
#include <SkSurface.h>
#include <SkCanvas.h>
#include <SkPath.h>
#include <SkPathBuilder.h>
#include <SkRRect.h>
#include <effects/SkGradient.h>
#include <SkImageFilter.h>
#include <SkImageFilters.h>
#include <SkMaskFilter.h>
#include <SkBlurTypes.h>
#include <SkTextBlob.h>
#include <SkTypeface.h>
#include <SkFont.h>

namespace cycfi::artist
{
   class canvas::canvas_state
   {
   public:

      struct blur_info
      {
         point    _offset;
         float    _blur;
         color    _color;
      };

      canvas_state();

      SkPathBuilder&    path();
      SkPaint&          fill_paint();
      SkPaint&          stroke_paint();
      class font&       font();
      int&              text_align();
      artist::path::fill_rule_enum& fill_rule();
      SkPaint&          clear_paint();
      blur_info&        shadow();
      bool&             shadow_visible();
      float&            blur();

      void              save();
      void              restore();
      affine_transform  get_inv_affine() const;
      void              set_inv_affine(affine_transform xf);

      static SkPaint&   get_fill_paint(canvas const& cnv);

   private:

      struct state_info
      {
         state_info()
         {
            _fill_paint.setAntiAlias(true);
            _fill_paint.setStyle(SkPaint::kFill_Style);
            _stroke_paint.setAntiAlias(true);
            _stroke_paint.setStyle(SkPaint::kStroke_Style);

            // The W3C defaults. Skia's own are a hairline and a limit of 4.
            _stroke_paint.setStrokeWidth(1);
            _stroke_paint.setStrokeMiter(10);
         }

         SkPaint        _fill_paint;
         SkPaint        _stroke_paint;
         class font     _font;
         int            _text_align = 0;
         artist::path::fill_rule_enum
                        _fill_rule = artist::path::fill_winding;
         blur_info      _shadow = {{0, 0}, 0, colors::black};
         bool           _shadow_visible = false;
         float          _blur = 0;
      };

      using state_info_ptr = std::unique_ptr<state_info>;
      using state_info_stack = std::stack<state_info_ptr>;

      state_info*       current() { return _stack.top().get(); }
      state_info const* current() const { return _stack.top().get(); }

      state_info_stack  _stack;

      // The current path is not part of the state, as in the W3C API: a
      // restore keeps the path that was being built.
      SkPathBuilder     _path;
      SkPaint           _clear_paint;
      affine_transform  _inv_affine;
   };

   canvas::canvas_state::canvas_state()
   {
      _stack.push(std::make_unique<state_info>());
      _clear_paint.setAntiAlias(true);
      _clear_paint.setStyle(SkPaint::kFill_Style);
      _clear_paint.setBlendMode(SkBlendMode::kClear);
   }

   SkPathBuilder& canvas::canvas_state::path()
   {
      return _path;
   }

   SkPaint& canvas::canvas_state::fill_paint()
   {
      return current()->_fill_paint;
   }

   SkPaint& canvas::canvas_state::stroke_paint()
   {
      return current()->_stroke_paint;
   }

   class font& canvas::canvas_state::font()
   {
      return current()->_font;
   }

   int& canvas::canvas_state::text_align()
   {
      return current()->_text_align;
   }

   artist::path::fill_rule_enum& canvas::canvas_state::fill_rule()
   {
      return current()->_fill_rule;
   }

   SkPaint& canvas::canvas_state::clear_paint()
   {
      return _clear_paint;
   }

   canvas::canvas_state::blur_info& canvas::canvas_state::shadow()
   {
      return current()->_shadow;
   }

   bool& canvas::canvas_state::shadow_visible()
   {
      return current()->_shadow_visible;
   }

   float& canvas::canvas_state::blur()
   {
      return current()->_blur;
   }

   void canvas::canvas_state::save()
   {
      _stack.push(std::make_unique<state_info>(*current()));
   }

   void canvas::canvas_state::restore()
   {
      if (_stack.size())
         _stack.pop();
   }

   SkPaint& canvas::canvas_state::get_fill_paint(canvas const& cnv)
   {
      return cnv._state->fill_paint();
   }

   affine_transform canvas::canvas_state::get_inv_affine() const
   {
      return _inv_affine;
   }

   void canvas::canvas_state::set_inv_affine(affine_transform xf)
   {
      _inv_affine = xf;
   }

   namespace
   {
      // The blur and the shadow are in the canvas's initial user space, so
      // the transform in effect does not change them, as in the W3C canvas
      // API. Skia applies them in local space: this maps them there. None
      // for a transform that cannot be inverted.
      struct local_space
      {
         double            base_scale;    // initial user space to device
         double            sx, sy;        // local space to device, per axis
         SkVector          shadow_offset;

         SkScalar          sigma_x(double sigma) const { return sigma * base_scale / sx; }
         SkScalar          sigma_y(double sigma) const { return sigma * base_scale / sy; }
      };

      std::optional<local_space> to_local(
         SkCanvas* cnv, canvas::canvas_state& state)
      {
         auto base = state.get_inv_affine().invert();
         double const base_scale =
            std::sqrt(std::abs(base.a * base.d - base.c * base.b));

         SkScalar m[6];
         (void) cnv->getTotalMatrix().asAffine(m);
         double det = m[0] * m[3] - m[2] * m[1];
         if (det == 0)
            return std::nullopt;

         auto const& sh = state.shadow();
         double dx = base.a * sh._offset.x + base.c * sh._offset.y;
         double dy = base.b * sh._offset.x + base.d * sh._offset.y;
         double lx = (m[3] * dx - m[2] * dy) / det;
         double ly = (m[0] * dy - m[1] * dx) / det;

         return local_space{
            base_scale
          , std::hypot(m[0], m[1])
          , std::hypot(m[2], m[3])
          , {SkScalar(lx), SkScalar(ly)}
         };
      }

      // The paint with the current blur and shadow, if any, as image
      // filters. The blur comes first and the shadow is cast from what it
      // leaves, the W3C order of a filter and a shadow.
      SkPaint shadowed(
         SkCanvas* cnv, canvas::canvas_state& state, SkPaint paint)
      {
         bool const blurred = state.blur() > 0;
         if (!state.shadow_visible() && !blurred)
            return paint;

         auto const local = to_local(cnv, state);
         if (!local)
            return paint;

         sk_sp<SkImageFilter> filter;
         if (blurred)
         {
            filter = SkImageFilters::Blur(
               local->sigma_x(state.blur()), local->sigma_y(state.blur()), nullptr);
         }

         if (state.shadow_visible())
         {
            auto const& sh = state.shadow();
            auto c = sh._color;
            filter = SkImageFilters::DropShadow(
               local->shadow_offset.x(), local->shadow_offset.y()
             , local->sigma_x(sh._blur / 2), local->sigma_y(sh._blur / 2)
             , SkColor4f{c.red, c.green, c.blue, c.alpha}.toSkColor()
             , filter
            );
         }

         paint.setImageFilter(filter);
         return paint;
      }

      bool is_unbounded(SkBlendMode mode)
      {
         return mode == SkBlendMode::kSrcIn || mode == SkBlendMode::kSrcOut
            || mode == SkBlendMode::kDstIn || mode == SkBlendMode::kDstATop
            || mode == SkBlendMode::kSrc;
      }

      // The unbounded operators clear the destination outside what is
      // drawn, as far as the clip. Draw into a layer with source-over; the
      // layer is then composited with the operator.
      template <typename F>
      void with_blend(SkCanvas* cnv, SkPaint const& paint, F&& draw)
      {
         auto mode = paint.asBlendMode().value_or(SkBlendMode::kSrcOver);
         if (!is_unbounded(mode))
         {
            draw(paint);
            return;
         }

         SkPaint layer;
         layer.setBlendMode(mode);
         cnv->saveLayer(nullptr, &layer);
         SkPaint inner = paint;
         inner.setBlendMode(SkBlendMode::kSrcOver);
         draw(inner);
         cnv->restore();
      }

      // A shadow under a filled rectangle, rounded rectangle or oval, drawn
      // as the shape itself, offset and blurred by a mask filter, before the
      // shape. Skia's GPU backends blur those shapes analytically, straight
      // into the target, where the drop shadow image filter (shadowed) draws
      // the shape into a layer, blurs the layer in passes and composites it,
      // recording a layer and a filter for each on the CPU as well.
      // It is the same picture when the fill has one alpha all over the
      // shape (a solid color, or an opaque shader): the shadow takes the
      // paint's alpha, as the filter would. Anything else (a stroke, a
      // translucent shader, a blur, a blend mode other than source-over,
      // uneven scales) returns false, and the filter does it.
      bool draw_fast_shadow(
         SkCanvas* cnv, canvas::canvas_state& state
       , SkPath const& path, SkPaint const& paint)
      {
         if (!state.shadow_visible() || state.blur() > 0)
            return false;
         if (paint.getStyle() != SkPaint::kFill_Style
            || paint.getPathEffect() || paint.getMaskFilter()
            || paint.getColorFilter() || paint.getImageFilter())
            return false;
         if (paint.asBlendMode().value_or(SkBlendMode::kClear) != SkBlendMode::kSrcOver)
            return false;
         if (paint.getShader() && !paint.getShader()->isOpaque())
            return false;
         if (path.isInverseFillType())
            return false;

         SkRect rect;
         SkRRect rrect;
         enum { is_rect, is_rrect, is_oval } shape;
         if (path.isRect(&rect))
            shape = is_rect;
         else if (path.isOval(&rect))
            shape = is_oval;
         else if (path.isRRect(&rrect))
            shape = is_rrect;
         else
            return false;

         // One sigma for both axes: the mask filter takes one.
         auto const local = to_local(cnv, state);
         if (!local || std::abs(local->sx - local->sy) > 1e-3 * std::max(local->sx, local->sy))
            return false;

         // Skia multiplies a shader by the paint's alpha, as it does a color.
         auto const& sh = state.shadow();
         auto c = sh._color;
         auto const sigma = local->sigma_x(sh._blur / 2);
         SkPaint sp;
         sp.setAntiAlias(paint.isAntiAlias());
         sp.setColor4f(SkColor4f{c.red, c.green, c.blue, c.alpha * paint.getAlphaf()});
         if (sigma > 0)
            sp.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, sigma, true));

         auto draw = [&](SkPaint const& p)
         {
            switch (shape)
            {
               case is_rect:  cnv->drawRect(rect, p); break;
               case is_oval:  cnv->drawOval(rect, p); break;
               case is_rrect: cnv->drawRRect(rrect, p); break;
            }
         };
         cnv->save();
         cnv->translate(local->shadow_offset.x(), local->shadow_offset.y());
         if (shape != is_rrect
            || !detail::draw_shadow_mask(cnv, rrect, sigma, sp))
            draw(sp);
         cnv->restore();
         draw(paint);   // the shape over it, as the filter would have drawn it
         return true;
      }

      void draw_path(
         SkCanvas* cnv, canvas::canvas_state& state
       , SkPath const& path, SkPaint const& paint)
      {
         if (draw_fast_shadow(cnv, state, path, paint))
            return;
         with_blend(cnv, shadowed(cnv, state, paint), [&](SkPaint const& p)
         {
            cnv->drawPath(path, p);
         });
      }
   }

   canvas::canvas(canvas_impl* context_)
    : _context{context_}
    , _state{std::make_unique<canvas_state>()}
   {
      _state->set_inv_affine(transform().invert());
   }

   canvas::~canvas()
   {
   }

   void canvas::translate(point p)
   {
      _context->translate(p.x, p.y);
   }

   void canvas::rotate(float rad)
   {
      _context->rotate(rad * (180.0/pi));
   }

   void canvas::scale(point p)
   {
      _context->scale(p.x, p.y);
   }

   void canvas::skew(double sx, double sy)
   {
      // sx and sy are angles, as for affine_transform::skew: sx shears y
      // with x, sy shears x with y. SkCanvas::skew takes (xy, yx) factors.
      _context->skew(std::tan(sy), std::tan(sx));
   }

   point canvas::device_to_user(point p)
   {
      // Get the current transform
      auto af = transform();

      // Undo the initial transform
      auto xaf = af * _state->get_inv_affine();

      // Map the point to the inverted `xaf` transform
      auto up = xaf.invert().apply(p);

      return {float(up.x), float(up.y)};
   }

   point canvas::user_to_device(point p)
   {
      // Get the current transform
      auto af = transform();

      // Undo the initial transform
      auto xaf = af * _state->get_inv_affine();

      // Map the point to the `xaf` transform
      auto up = xaf.apply(p);

      return {float(up.x), float(up.y)};
   }

   affine_transform canvas::transform() const
   {
      auto mat = _context->getTotalMatrix();
      SkScalar sc[6];
      (void) mat.asAffine(sc);
      return affine_transform{sc[0], sc[1], sc[2], sc[3], sc[4], sc[5]};
   }

   void canvas::transform(affine_transform const& mat)
   {
      transform(mat.a, mat.b, mat.c, mat.d, mat.tx, mat.ty);
   }

   void canvas::transform(double a, double b, double c, double d, double tx, double ty)
   {
      SkMatrix mat;
      SkScalar sc[9] = {float(a), float(b), float(c), float(d), float(tx), float(ty)};
      mat.setAffine(sc);
      _context->setMatrix(mat);
   }

   void canvas::save()
   {
      _context->save();
      _state->save();
   }

   void canvas::restore()
   {
      _context->restore();
      _state->restore();
   }

   void canvas::begin_group(float opacity)
   {
      _context->saveLayerAlphaf(nullptr, opacity);
      _state->save();
   }

   void canvas::end_group()
   {
      _context->restore();
      _state->restore();
   }

   void canvas::begin_path()
   {
      _state->path().reset();
   }

   void canvas::close_path()
   {
      _state->path().close();
   }

   namespace
   {
      // The fill rule is drawing state, not a property of the path being
      // built: the builder is reset by begin_path and emptied by every
      // paint, so the rule is stamped onto the SkPath at the point of use.
      SkPath with_fill_rule(SkPath path, path::fill_rule_enum rule)
      {
         path.setFillType(
            rule == path::fill_winding?
               SkPathFillType::kWinding : SkPathFillType::kEvenOdd
         );
         return path;
      }
   }

   void canvas::fill()
   {
      auto path = with_fill_rule(_state->path().detach(), _state->fill_rule());
      draw_path(_context, *_state, path, _state->fill_paint());
   }

   void canvas::fill_preserve()
   {
      auto path = with_fill_rule(_state->path().snapshot(), _state->fill_rule());
      draw_path(_context, *_state, path, _state->fill_paint());
   }

   void canvas::stroke()
   {
      auto path = _state->path().detach();
      draw_path(_context, *_state, path, _state->stroke_paint());
   }

   void canvas::stroke_preserve()
   {
      auto path = _state->path().snapshot();
      draw_path(_context, *_state, path, _state->stroke_paint());
   }

   void canvas::clip()
   {
      _context->clipPath(
         with_fill_rule(_state->path().detach(), _state->fill_rule()), true
      );
   }

   void canvas::clip(class path const& p)
   {
      _context->clipPath(p.impl()->snapshot(), true);
   }

   rect canvas::clip_extent() const
   {
      // getLocalClipBounds pads the clip by a pixel for antialiasing. Map
      // the device clip back to user space instead.
      SkMatrix inverse;
      if (!_context->getTotalMatrix().invert(&inverse))
         return {};
      auto r = inverse.mapRect(SkRect::Make(_context->getDeviceClipBounds()));
      return {r.left(), r.top(), r.right(), r.bottom()};
   }

   rect canvas::fill_extent() const
   {
      auto r = _state->path().snapshot().getBounds();
      return {r.left(), r.top(), r.right(), r.bottom()};
   }

   bool canvas::point_in_path(point p) const
   {
      return with_fill_rule(_state->path().snapshot(), _state->fill_rule())
         .contains(p.x, p.y);
   }

   void canvas::move_to(point p)
   {
      _state->path().moveTo(p.x, p.y);
   }

   void canvas::line_to(point p)
   {
      _state->path().lineTo(p.x, p.y);
   }

   void canvas::arc_to(point p1, point p2, float radius)
   {
      _state->path().arcTo({p1.x, p1.y}, {p2.x, p2.y}, radius);
   }

   void canvas::arc(
      point p, float radius,
      float start_angle, float end_angle,
      bool ccw
   )
   {
      radius = std::max(radius, 0.0f);
      auto start = start_angle * 180 / pi;
      auto sweep = detail::arc_sweep(start_angle, end_angle, ccw) * 180 / pi;
      SkRect const oval{p.x-radius, p.y-radius, p.x+radius, p.y+radius};

      // Skia cannot sweep a whole turn in one arc, which comes out as a
      // point: a full circle goes as two halves.
      if (std::abs(sweep) >= 360 - 1e-3)
      {
         _state->path().arcTo(oval, start, sweep / 2, false);
         _state->path().arcTo(oval, start + sweep / 2, sweep / 2, false);
         return;
      }

      _state->path().arcTo(
         {p.x-radius, p.y-radius, p.x+radius, p.y+radius},
         start, sweep, false
      );
   }

   void canvas::add_rect(rect const& r)
   {
      _state->path().addRect({r.left, r.top, r.right, r.bottom});
   }

   void canvas::add_circle(struct circle const& c)
   {
      _state->path().addCircle(c.cx, c.cy, c.radius);
   }

   void canvas::add_path(path const& p)
   {
      _state->path() = *p.impl();
   }

   void canvas::clear_rect(rect const& r)
   {
      _context->drawRect({r.left, r.top, r.right, r.bottom}, _state->clear_paint());
   }

   void canvas::quadratic_curve_to(point cp, point end)
   {
      _state->path().quadTo(cp.x, cp.y, end.x, end.y);
   }

   void canvas::bezier_curve_to(point cp1, point cp2, point end)
   {
      _state->path().cubicTo(cp1.x, cp1.y, cp2.x, cp2.y, end.x, end.y);
   }

   void canvas::fill_style(color c)
   {
      _state->fill_paint().setColor4f({c.red, c.green, c.blue, c.alpha}, nullptr);
      _state->fill_paint().setShader(nullptr);
   }

   void canvas::stroke_style(color c)
   {
      _state->stroke_paint().setColor4f({c.red, c.green, c.blue, c.alpha}, nullptr);
      _state->stroke_paint().setShader(nullptr);
   }

   void canvas::line_width(float w)
   {
      // Zero, negative, infinite and NaN widths are ignored.
      if (!(w > 0) || !std::isfinite(w))
         return;
      _state->stroke_paint().setStrokeWidth(w);
   }

   void canvas::line_cap(line_cap_enum cap_)
   {
      SkPaint::Cap cap = SkPaint::kButt_Cap;
      switch (cap_)
      {
         case line_cap_enum::butt:     cap = SkPaint::kButt_Cap; break;
         case line_cap_enum::round:    cap = SkPaint::kRound_Cap; break;
         case line_cap_enum::square:   cap = SkPaint::kSquare_Cap; break;
      }
      _state->stroke_paint().setStrokeCap(cap);
   }

   void canvas::line_join(join_enum join_)
   {
      SkPaint::Join join = SkPaint::kMiter_Join;
      switch (join_)
      {
         case join_enum::bevel_join:   join = SkPaint::kBevel_Join; break;
         case join_enum::round_join:   join = SkPaint::kRound_Join; break;
         case join_enum::miter_join:   join = SkPaint::kMiter_Join; break;
      }
      _state->stroke_paint().setStrokeJoin(join);
   }

   void canvas::miter_limit(float limit)
   {
      // Zero, negative, infinite and NaN limits are ignored.
      if (!(limit > 0) || !std::isfinite(limit))
         return;
      _state->stroke_paint().setStrokeMiter(limit);
   }

   void canvas::shadow_style(point offset, float blur, color c)
   {
      // Kept in the state and applied at each draw (see shadowed). A shadow
      // is drawn only if it can be seen: a color that is not fully
      // transparent, and an offset or a blur.
      _state->shadow() = {offset, blur, c};
      _state->shadow_visible() =
         c.alpha > 0 && (blur > 0 || offset.x != 0 || offset.y != 0);
   }

   void canvas::blur_style(float radius)
   {
      // Kept in the state and applied at each draw (see shadowed). Negative,
      // infinite and NaN radii are ignored; zero is no blur.
      if (!(radius >= 0) || !std::isfinite(radius))
         return;
      _state->blur() = radius;
   }

   void canvas::global_composite_operation(composite_op_enum mode)
   {
      SkBlendMode mode_ = SkBlendMode::kSrcOver;
      switch (mode)
      {
         case source_over:       mode_ = SkBlendMode::kSrcOver;      break;
         case source_atop:       mode_ = SkBlendMode::kSrcATop;      break;
         case source_in:         mode_ = SkBlendMode::kSrcIn;        break;
         case source_out:        mode_ = SkBlendMode::kSrcOut;       break;

         case destination_over:  mode_ = SkBlendMode::kDstOver;      break;
         case destination_atop:  mode_ = SkBlendMode::kDstATop;      break;
         case destination_in:    mode_ = SkBlendMode::kDstIn;        break;
         case destination_out:   mode_ = SkBlendMode::kDstOut;       break;

         // W3C lighter = Porter-Duff Plus (additive: Cs + Cd).
         case lighter:           mode_ = SkBlendMode::kPlus;         break;
         // darker: W3C PlusDarker = max(0, Cs+Cd-1). Skia has no native equivalent;
         // kDarken (channel-min) is used as a known approximation.
         case darker:            mode_ = SkBlendMode::kDarken;       break;
         case copy:              mode_ = SkBlendMode::kSrc;          break;
         case xor_:              mode_ = SkBlendMode::kXor;          break;

         case difference:        mode_ = SkBlendMode::kDifference;   break;
         case exclusion:         mode_ = SkBlendMode::kExclusion;    break;
         case multiply:          mode_ = SkBlendMode::kMultiply;     break;
         case screen:            mode_ = SkBlendMode::kScreen;       break;

         case color_dodge:       mode_ = SkBlendMode::kColorDodge;   break;
         case color_burn:        mode_ = SkBlendMode::kColorBurn;    break;
         case soft_light:        mode_ = SkBlendMode::kSoftLight;    break;
         case hard_light:        mode_ = SkBlendMode::kHardLight;    break;

         case hue:               mode_ = SkBlendMode::kHue;          break;
         case saturation:        mode_ = SkBlendMode::kSaturation;   break;
         case color_op:          mode_ = SkBlendMode::kColor;        break;
         case luminosity:        mode_ = SkBlendMode::kLuminosity;   break;
      };
      _state->stroke_paint().setBlendMode(mode_);
      _state->fill_paint().setBlendMode(mode_);
   }

   namespace
   {
      void convert_gradient(
         canvas::gradient const& gr
       , std::vector<SkColor4f>& colors_
       , std::vector<SkScalar>& pos
      )
      {
         // Stops may be added in any order; Skia needs them by offset. The
         // sort is stable, so stops at one offset keep the order they were
         // added in, as the W3C API specifies.
         auto stops = gr.color_space;
         std::stable_sort(stops.begin(), stops.end(),
            [](auto const& a, auto const& b) { return a.offset < b.offset; });

         for (auto const& ccs : stops)
         {
            colors_.push_back(
               SkColor4f{
                  ccs.color.red
                , ccs.color.green
                , ccs.color.blue
                , ccs.color.alpha
               }
            );
            pos.push_back(ccs.offset);
         }
      }

      // Build an SkGradient from artist gradient color stops. The W3C API
      // interpolates premultiplied colors in sRGB, as Cairo and Quartz 2D do,
      // not in linear light.
      SkGradient make_sk_gradient(
         std::vector<SkColor4f> const& colors_
       , std::vector<SkScalar> const& pos
      )
      {
         SkGradient::Interpolation interp;
         interp.fInPremul     = SkGradient::Interpolation::InPremul::kYes;
         interp.fColorSpace   = SkGradient::Interpolation::ColorSpace::kSRGB;

         SkGradient::Colors color_spec(
            SkSpan<const SkColor4f>(colors_.data(), colors_.size()),
            SkSpan<const float>(pos.data(), pos.size()),
            SkTileMode::kClamp,
            SkColorSpace::MakeSRGB()
         );
         return SkGradient(color_spec, interp);
      }

      // A gradient with no stops paints nothing, as the W3C API specifies.
      // Skia makes no shader from no colors and would fall back to the
      // paint's own color.
      void paint_nothing(SkPaint& paint)
      {
         paint.setShader(nullptr);
         paint.setColor(SK_ColorTRANSPARENT);
      }

      void set_linear(canvas::linear_gradient const& gr, SkPaint& paint)
      {
         paint.setColor(SkColorSetRGB(0, 0, 0));
         SkPoint points[2] = {
            {gr.start.x, gr.start.y},
            {gr.end.x, gr.end.y}
         };
         std::vector<SkColor4f> colors_;
         std::vector<SkScalar> pos;
         convert_gradient(gr, colors_, pos);
         if (colors_.empty())
            return paint_nothing(paint);
         paint.setShader(SkShaders::LinearGradient(points, make_sk_gradient(colors_, pos)));
      }

      void set_radial(canvas::radial_gradient const& gr, SkPaint& paint)
      {
         paint.setColor(SkColorSetRGB(0, 0, 0));
         std::vector<SkColor4f> colors_;
         std::vector<SkScalar> pos;
         convert_gradient(gr, colors_, pos);
         // Two identical circles also paint nothing, where Skia would paint
         // the last stop's color.
         if (colors_.empty() ||
            (gr.c1 == gr.c2 && gr.c1_radius == gr.c2_radius))
            return paint_nothing(paint);
         paint.setShader(
            SkShaders::TwoPointConicalGradient(
               {gr.c1.x, gr.c1.y}, gr.c1_radius
             , {gr.c2.x, gr.c2.y}, gr.c2_radius
             , make_sk_gradient(colors_, pos)
            ));
      }
   }

   void canvas::fill_style(linear_gradient const& gr)
   {
      set_linear(gr, _state->fill_paint());
   }

   void canvas::fill_style(radial_gradient const& gr)
   {
      set_radial(gr, _state->fill_paint());
   }

   void canvas::stroke_style(linear_gradient const& gr)
   {
      set_linear(gr, _state->stroke_paint());
   }

   void canvas::stroke_style(radial_gradient const& gr)
   {
      set_radial(gr, _state->stroke_paint());
   }

   void canvas::font(class font const& font_)
   {
      _state->font() = font_;
   }

   void canvas::fill_rule(path::fill_rule_enum rule)
   {
      _state->fill_rule() = rule;
   }

   namespace
   {
      // What drawing a text in a font takes: its glyphs, its width and the
      // font's metrics. Kept, so that a text is laid out the first time it
      // is drawn and not at each paint. The GPU backend also keeps its own
      // work on a text by the identity of its blob, which it can only find
      // again if it is given the same blob.
      struct laid_out_text
      {
         sk_sp<SkTextBlob>    blob;
         float                width;
         font::metrics_info   metrics;
      };

      // Longer texts are laid out at each draw: the cache is bounded by
      // its number of entries, so its entries have to be small.
      constexpr std::size_t max_kept_text = 256;

      laid_out_text lay_out(font const& font_, std::string_view utf8)
      {
         auto make = [&]() -> laid_out_text
         {
            return {
               detail::make_text_blob(*font_.impl(), utf8)
             , font_.measure_text(utf8)
             , font_.metrics()
            };
         };

         if (utf8.size() > max_kept_text)
            return make();
         return detail::get_measure_cache<font, laid_out_text>().get(
            font_.impl().get(), font_, utf8, make);
      }

      void prepare_text(laid_out_text const& text, int text_align, point& p)
      {
         auto const& metrics = text.metrics;
         switch (text_align & 0x1C)
         {
            case canvas::top:    p.y += metrics.ascent; break;
            case canvas::middle: p.y += (metrics.ascent - metrics.descent)/2; break;
            case canvas::bottom: p.y -= metrics.descent; break;
            default: break;
         }

         switch (text_align & 0x3)
         {
            case canvas::center: p.x -= text.width/2; break;
            case canvas::right:  p.x -= text.width; break;
            default: break;
         }
      }
   }

   void canvas::fill_text(std::string_view utf8, point p)
   {
      auto const text = lay_out(_state->font(), utf8);
      prepare_text(text, _state->text_align(), p);
      auto paint = shadowed(_context, *_state, _state->fill_paint());
      with_blend(_context, paint, [&](SkPaint const& q)
      {
         _context->drawTextBlob(text.blob.get(), p.x, p.y, q);
      });
   }

   void canvas::stroke_text(std::string_view utf8, point p)
   {
      auto const text = lay_out(_state->font(), utf8);
      prepare_text(text, _state->text_align(), p);
      auto paint = shadowed(_context, *_state, _state->stroke_paint());
      with_blend(_context, paint, [&](SkPaint const& q)
      {
         _context->drawTextBlob(text.blob.get(), p.x, p.y, q);
      });
   }

   canvas::text_metrics canvas::measure_text(std::string_view utf8)
   {
      auto const& f = _state->font();
      auto measure = [&]() -> text_metrics
      {
         auto m = f.metrics();
         auto width = f.measure_text(utf8);
         return {
            m.ascent
          , m.descent
          , m.leading
          , {width, m.ascent + m.descent + m.leading}
         };
      };

      return detail::get_measure_cache<artist::font, text_metrics>().get(
         f.impl().get(), f, utf8, measure);
   }

   void canvas::text_align(int align)
   {
      _state->text_align() = align;
   }

   void canvas::text_align(text_halign align)
   {
      auto& a = _state->text_align();
      a = (a & ~0x3) | align;
   }

   void canvas::text_baseline(text_valign align)
   {
      auto& a = _state->text_align();
      a = (a & ~0x1C) | align;
   }

   namespace
   {
      // A picture is drawn as it is, as on the other backends: the fill's
      // color, its alpha included, and its gradient do not apply. Its
      // blend mode and shadow do.
      SkPaint picture_paint(SkCanvas* cnv, canvas::canvas_state& state)
      {
         auto paint = state.fill_paint();
         paint.setShader(nullptr);
         paint.setColor(SK_ColorBLACK);
         return shadowed(cnv, state, paint);
      }

      // The image a bitmap is drawn from: the one kept with it (see
      // image_impl::drawn), made on the first draw. It holds a reference to
      // the bitmap's pixels until its last user, the GPU backend included,
      // lets it go. Skia calls the release proc only for an image it made,
      // so the reference is handed over only then. While an offscreen_image
      // is drawing into the bitmap, the pixels are still changing: a copy.
      sk_sp<SkImage> image_to_draw(image_impl& impl, SkBitmap const& bitmap)
      {
         if (impl.offscreens > 0)
            return bitmap.asImage();
         if (!impl.drawn && bitmap.pixelRef())
         {
            sk_sp<SkPixelRef> pixels{SkRef(bitmap.pixelRef())};
            impl.drawn = SkImages::RasterFromPixmap(
               bitmap.pixmap(),
               [](void const*, SkImages::ReleaseContext pixels)
               {
                  static_cast<SkPixelRef*>(pixels)->unref();
               },
               pixels.get());
            if (impl.drawn)
               (void) pixels.release();
         }
         return impl.drawn;
      }
   }

   void canvas::draw(image const& pic, rect const& src, rect const& dest)
   {
      auto paint = picture_paint(_context, *_state);
      auto draw_picture =
         [&](auto const& that)
         {
            using T = std::decay_t<decltype(that)>;
            if constexpr(std::is_same_v<T, extent>)
            {
            }
            if constexpr(std::is_same_v<T, sk_sp<SkPicture>>)
            {
               SkMatrix mat;
               mat.setScale(dest.width()/src.width(), dest.height()/src.height());
               mat.setTranslate(dest.left-src.left, dest.top-src.top);
               with_blend(_context, paint, [&](SkPaint const& q)
               {
                  _context->drawPicture(that, &mat, &q);
               });
            }
            if constexpr(std::is_same_v<T, SkBitmap>)
            {
               // src is in logical units; map it to the bitmap's pixels.
               float s = pic.scale();
               auto const src_px = SkRect{
                  src.left * s, src.top * s
                , src.right * s, src.bottom * s
               };

               // Mipmaps keep a large downscale from aliasing: plain linear
               // reads only the 2x2 source pixels nearest each sample. Skia
               // drops them under the strict constraint, which keeps the
               // sampling inside src, so that is used only when src is a
               // part of the bitmap.
               auto const whole = src_px.contains(
                  SkRect::MakeIWH(that.width(), that.height()));
               auto const image = image_to_draw(*pic.impl(), that);
               if (!image)
                  return;
               with_blend(_context, paint, [&](SkPaint const& q)
               {
                  _context->drawImageRect(
                     image,
                     src_px,
                     SkRect{dest.left, dest.top, dest.right, dest.bottom},
                     // Smoothed, as Cairo and Quartz 2D scale; Skia's
                     // default samples the nearest pixel.
                     SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear),
                     &q,
                     whole?
                        SkCanvas::kFast_SrcRectConstraint :
                        SkCanvas::kStrict_SrcRectConstraint
                  );
               });
            }
         };

      return std::visit(draw_picture, pic.impl()->base());
   }

   void canvas::draw(canvas_layer const& layer, rect const& dest)
   {
      // A snapshot of a GPU surface shares its texture; it is released before
      // the next frame draws into the layer, so no copy is made.
      // Only the part the layer covers: its pixels are rounded up.
      auto const& impl = *layer.impl();
      auto snapshot = impl.surface->makeImageSnapshot();
      auto const covered = SkRect::MakeWH(
         std::min(impl.size.x * impl.scale, float(snapshot->width()))
       , std::min(impl.size.y * impl.scale, float(snapshot->height()))
      );
      auto paint = picture_paint(_context, *_state);
      with_blend(_context, paint, [&](SkPaint const& q)
      {
         _context->drawImageRect(
            snapshot,
            covered,
            SkRect{dest.left, dest.top, dest.right, dest.bottom},
            SkSamplingOptions(SkFilterMode::kLinear),
            &q,
            SkCanvas::kStrict_SrcRectConstraint
         );
      });
   }

   void canvas::draw(canvas_layer const& layer, point pos)
   {
      auto const size = layer.size();
      draw(layer, rect{pos.x, pos.y, pos.x + size.x, pos.y + size.y});
   }

   canvas::path_holder::path_holder(canvas& cnv)
    : _cnv(cnv)
    , _saved(new SkPathBuilder(cnv._state->path()))
   {
      cnv._state->path().reset();
   }

   canvas::path_holder::~path_holder()
   {
      auto* saved = static_cast<SkPathBuilder*>(_saved);
      _cnv._state->path() = *saved;
      delete saved;
   }

   void canvas::add_round_rect_impl(rect const& r, float radius)
   {
      SkRRect rrect;
      rrect.setRectXY({r.left, r.top, r.right, r.bottom}, radius, radius);
      _state->path().addRRect(rrect);
   }

}
