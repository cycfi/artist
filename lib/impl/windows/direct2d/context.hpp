/*=============================================================================
   Copyright (c) 2016-2026 Joel de Guzman

   Distributed under the MIT License [ https://opensource.org/licenses/MIT ]

   Direct2D backend low-level context. Ported from the 2020 `direct2d` branch
   and adapted to the current `canvas_impl` seam: `canvas_impl` == `d2d::context`,
   a thin holder of the active render target + canvas state. The HWND render
   loop and device-loss recovery live in the host (examples/host/windows/
   direct2d_app.cpp); the headless WIC offscreen path lives in image.cpp.
=============================================================================*/
#if !defined(ARTIST_D2D_CONTEXT_JUNE_7_2026)
#define ARTIST_D2D_CONTEXT_JUNE_7_2026

#include <algorithm>
#include <functional>
#include <vector>
#include <windows.h>
#include <artist/canvas.hpp>
#include <d2d1.h>
#include <d2d1_1.h>
#include <d2d1helper.h>
#include <d2d1effects.h>     // CLSID_D2D1Composite / GaussianBlur / 2DAffineTransform
#include <d2d1effects_1.h>   // CLSID_D2D1Blend + D2D1_BLEND_MODE (blend composite ops)
#include <dwrite.h>
#include <wincodec.h>
#include <memory>
#include <stdexcept>

namespace cycfi::artist::d2d
{
   ////////////////////////////////////////////////////////////////////////////
   // Low-level D2D type aliases
   ////////////////////////////////////////////////////////////////////////////
   using render_target                 = ID2D1RenderTarget;
   using hwnd_render_target            = ID2D1HwndRenderTarget;
   using factory                       = ID2D1Factory;
   using bitmap                        = ID2D1Bitmap;
   using bitmap_render_target          = ID2D1BitmapRenderTarget;
   using device_context                = ID2D1DeviceContext;

   using brush                         = ID2D1Brush;
   using solid_color_brush             = ID2D1SolidColorBrush;
   using linear_gradient_brush         = ID2D1LinearGradientBrush;
   using radial_gradient_brush         = ID2D1RadialGradientBrush;
   using geometry                      = ID2D1Geometry;
   using geometry_group                = ID2D1GeometryGroup;
   using fill_mode                     = D2D1_FILL_MODE;
   using rect_geometry                 = ID2D1RectangleGeometry;
   using round_rect_geometry           = ID2D1RoundedRectangleGeometry;
   using ellipse_geometry              = ID2D1EllipseGeometry;
   using path_geometry                 = ID2D1PathGeometry;
   using geometry_sink                 = ID2D1GeometrySink;
   using figure_begin                  = D2D1_FIGURE_BEGIN;
   using arc_segment                   = D2D1_ARC_SEGMENT;
   using quadratic_bezier_segment      = D2D1_QUADRATIC_BEZIER_SEGMENT;
   using bezier_segment                = D2D1_BEZIER_SEGMENT;
   using stroke_style                  = ID2D1StrokeStyle;
   using stroke_style_properties       = D2D1_STROKE_STYLE_PROPERTIES;
   using cap_style                     = D2D1_CAP_STYLE;
   using line_join                     = D2D1_LINE_JOIN;
   using gradient_stop                 = D2D1_GRADIENT_STOP;
   using gradient_stop_collection      = ID2D1GradientStopCollection;
   using matrix2x2f                    = D2D1::Matrix3x2F;
   using rectf                         = D2D1_RECT_F;
   using effect                        = ID2D1Effect;

   constexpr auto sweep_dir_ccw        = D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE;
   constexpr auto sweep_dir_cw         = D2D1_SWEEP_DIRECTION_CLOCKWISE;
   constexpr auto arc_small            = D2D1_ARC_SIZE_SMALL;
   constexpr auto arc_large            = D2D1_ARC_SIZE_LARGE;
   constexpr auto figure_path_open     = D2D1_FIGURE_END_OPEN;
   constexpr auto figure_end_closed    = D2D1_FIGURE_END_CLOSED;
   constexpr auto figure_begin_hollow  = D2D1_FIGURE_BEGIN_HOLLOW;
   constexpr auto figure_begin_filled  = D2D1_FIGURE_BEGIN_FILLED;

   constexpr auto line_join_miter      = D2D1_LINE_JOIN_MITER;
   constexpr auto line_join_bevel      = D2D1_LINE_JOIN_BEVEL;
   constexpr auto line_join_round      = D2D1_LINE_JOIN_ROUND;
   constexpr auto cap_style_flat       = D2D1_CAP_STYLE_FLAT;
   constexpr auto cap_style_square     = D2D1_CAP_STYLE_SQUARE;
   constexpr auto cap_style_round      = D2D1_CAP_STYLE_ROUND;

   constexpr auto fill_mode_winding    = D2D1_FILL_MODE_WINDING;
   constexpr auto fill_mode_alternate  = D2D1_FILL_MODE_ALTERNATE;

   ////////////////////////////////////////////////////////////////////////////
   // The main factory (singleton) and the shared WIC factory.
   ////////////////////////////////////////////////////////////////////////////
   factory&             get_factory();
   IWICImagingFactory&  get_wic_factory();
   IDWriteFactory*      dwrite_factory();

   ////////////////////////////////////////////////////////////////////////////
   // Abstract canvas state hook (so device-dependent resources held by the
   // canvas can be recreated/discarded on device loss).
   ////////////////////////////////////////////////////////////////////////////
   struct context_state
   {
      virtual void         update(render_target& cnv) = 0;
      virtual void         discard() = 0;
      // Current user transform, so out-of-canvas drawers (text_run) can honor it.
      virtual matrix2x2f   current_matrix() const = 0;
   };

   ////////////////////////////////////////////////////////////////////////////
   // Gradient brushes, kept with the context so that they outlive the
   // canvases made on it: a window's context lasts as long as its target,
   // while a canvas lasts one paint. A gradient brush is a stop collection
   // and a brush, two device objects per creation, and widgets ask for the
   // same few theme gradients in every paint. They are keyed by their
   // colour stops; the geometry (points, radii) is set on the kept brush.
   // Small, with those in use towards the front, so lookups stay cheap.
   ////////////////////////////////////////////////////////////////////////////
   class gradient_cache
   {
   public:

      // See note 1.
      static constexpr std::size_t max_size = 16;

      using stops_type = std::vector<canvas::color_stop>;

      // The brush for these stops on this target, made by `make` if there
      // is none yet, other than `other`: a brush held as the other paint
      // is not shared, as its points are its own. Owned by the cache:
      // AddRef to keep.
                        template <typename Make>
      brush*            get(
                           stops_type const& stops, bool linear, float start
                         , render_target& target, brush const* other
                         , Make&& make);

      // Drop the brushes made for any target but this one.
      void              keep_only(render_target* target);
      void              clear()                   { keep_only(nullptr); }

   private:

      struct entry
      {
         stops_type     stops;
         bool           linear;
         float          start;      // radial_start, for radials
         brush*         paint;
         render_target* owner;
      };

      std::vector<entry> _entries;
   };

   // Notes
   //
   // 1. max_size, 16: a guess at how many distinct gradients one window's
   //    theme uses, with room to spare. The cost of too few is a brush made
   //    again; of too many, a longer search.

   ////////////////////////////////////////////////////////////////////////////
   // context: the type behind `canvas_impl`. A thin holder of the active
   // render target plus the canvas state hook. Target lifetime/device-loss is
   // owned by whoever created the target (host or offscreen_image).
   ////////////////////////////////////////////////////////////////////////////
   struct context
   {
                        context() = default;
      explicit          context(render_target* target) : _target{target} {}
                        ~context()                { _gradients.clear(); }

                        context(context const&) = delete;
      context&          operator=(context const&) = delete;

      render_target*    target() const            { return _target; }
      void              target(render_target* t);

      context_state*    state() const             { return _state; }
      void              state(context_state* s)   { _state = s; }

      gradient_cache&   gradients()               { return _gradients; }

      // Called before each draw: an offscreen image restarts a draw that
      // reading its pixels ended.
      void              resume() const            { if (before_draw) before_draw(); }
      std::function<void()> before_draw;

   private:

      render_target*    _target = nullptr;
      context_state*    _state = nullptr;
      gradient_cache    _gradients;
   };

   // A context that is given a target, the same one again included, starts
   // with no kept device objects: whoever recreates a target says so here.
   inline void context::target(render_target* t)
   {
      _gradients.clear();
      _target = t;
   }

   ////////////////////////////////////////////////////////////////////////////
   // offscreen_context: a compatible (in-memory) render target spun off the
   // active target. Used by the shadow-blur path.
   ////////////////////////////////////////////////////////////////////////////
   struct offscreen_context
   {
      explicit          offscreen_context(context& ctx);
                        offscreen_context(extent size, context& ctx);
                        ~offscreen_context();

      render_target*    target() const            { return _bm_target; }
      device_context*   dc();
      d2d::bitmap*      bitmap();

   private:

      d2d::bitmap*            _bm = nullptr;
      bitmap_render_target*   _bm_target = nullptr;
      device_context*         _dc = nullptr;
   };

   ////////////////////////////////////////////////////////////////////////////
   // Low-level utilities
   ////////////////////////////////////////////////////////////////////////////
   template <typename Interface>
   inline void release(Interface*& ptr)
   {
      if (ptr)
      {
         ptr->Release();
         ptr = nullptr;
      }
   }

   // The device behind a target, if it has one, for the caller to release.
   ID2D1Device* device_of(render_target& target);

   template <typename Make>
   inline brush* gradient_cache::get(
      stops_type const& stops, bool linear, float start
    , render_target& target, brush const* other, Make&& make)
   {
      auto same = [&](entry const& e)
      {
         auto same_stop = [](auto const& a, auto const& b)
         {
            return a.offset == b.offset && a.color.red == b.color.red
               && a.color.green == b.color.green
               && a.color.blue == b.color.blue
               && a.color.alpha == b.color.alpha;
         };
         return e.owner == &target && e.linear == linear
            && e.start == start && e.paint != other
            && std::equal(
               e.stops.begin(), e.stops.end()
             , stops.begin(), stops.end(), same_stop);
      };

      auto i = std::find_if(_entries.begin(), _entries.end(), same);
      if (i == _entries.end())
      {
         if (_entries.size() == max_size)
         {
            release(_entries.back().paint);
            _entries.pop_back();
         }
         // In the middle, so that it is not the next to go, nor ahead of
         // those in use.
         i = _entries.insert(
            _entries.begin() + _entries.size() / 2
          , {stops, linear, start, make(), &target});
      }
      else if (i != _entries.begin())
      {
         // One place forward: those in use gather at the front.
         std::iter_swap(i, i - 1);
         --i;
      }
      return i->paint;
   }

   inline void gradient_cache::keep_only(render_target* target)
   {
      auto foreign = [target](entry& e)
      {
         if (e.owner == target)
            return false;
         release(e.paint);
         return true;
      };
      _entries.erase(
         std::remove_if(_entries.begin(), _entries.end(), foreign)
       , _entries.end());
   }

   brush* make_paint(color c, render_target& cnv);
   brush* make_paint(canvas::linear_gradient const& lg, render_target& target);
   brush* make_paint(canvas::radial_gradient const& rg, render_target& target);

   // Where a radial gradient's ramp starts, as a fraction of the outer radius.
   float  radial_start(canvas::radial_gradient const& rg);

   // Access the backing WIC bitmap of an image (defined in image.cpp). Returns
   // nullptr for an empty image.
   IWICBitmap* wic_bitmap(image const& img);

   // The image's device bitmap for `target`, created on first use and cached
   // on the image until its pixels change or a different target asks. Owned
   // by the image: do not release.
   bitmap* image_bitmap(image const& img, render_target& target);

   template <typename Container>
   inline geometry_group* make_group(Container const& c, fill_mode mode)
   {
      geometry_group* group = nullptr;
      auto hr = get_factory().CreateGeometryGroup(
         mode
       , const_cast<geometry**>(c.data())
       , UINT32(c.size())
       , &group
      );
      if (!SUCCEEDED(hr))
         throw std::runtime_error{"Error: CreateGeometryGroup Fail."};
      return group;
   }
}

namespace cycfi::artist
{
   ////////////////////////////////////////////////////////////////////////////
   // canvas_layer_impl: a render target compatible with the canvas's target
   // (CreateCompatibleRenderTarget), on the same device and at the same DPI.
   // It stays in BeginDraw between frames; canvas::draw ends the draw to take
   // its bitmap, then begins the next one.
   ////////////////////////////////////////////////////////////////////////////
   class canvas_layer_impl
   {
   public:

                                 canvas_layer_impl() = default;
                                 ~canvas_layer_impl()
                                 {
                                    if (rt && drawing)
                                       rt->EndDraw();
                                    d2d::release(rt);
                                 }

                                 canvas_layer_impl(canvas_layer_impl const&) = delete;
      canvas_layer_impl&         operator=(canvas_layer_impl const&) = delete;

      d2d::bitmap_render_target* rt = nullptr;
      d2d::context               ctx;
      extent                     size;
      // The part of the bitmap, across and down, that size covers.
      extent                     used = {1, 1};
      bool                       drawing = false;
   };
}

#endif
