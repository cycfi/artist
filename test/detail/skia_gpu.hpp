/*=============================================================================
   Copyright (c) 2016-2026 Joel de Guzman

   Distributed under the MIT License [ https://opensource.org/licenses/MIT ]
=============================================================================*/
#if !defined(ARTIST_TEST_SKIA_GPU_JANUARY_1_2027)
#define ARTIST_TEST_SKIA_GPU_JANUARY_1_2027

#include <SkRefCnt.h>
#include <SkSurface.h>

namespace cycfi::artist::test
{
   // A surface on the GPU, as a view's is, of width by height pixels, or
   // null where there is no GPU to draw on. macOS only: Metal.
   sk_sp<SkSurface> gpu_surface(int width, int height);
}

#endif
