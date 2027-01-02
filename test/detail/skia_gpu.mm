/*=============================================================================
   Copyright (c) 2016-2026 Joel de Guzman

   Distributed under the MIT License [ https://opensource.org/licenses/MIT ]
=============================================================================*/
#include "skia_gpu.hpp"
#define CATCH_CONFIG_EXTERNAL_INTERFACES
#include <infra/catch.hpp>
#import <Metal/Metal.h>
#include <SkImageInfo.h>
#include <ganesh/GrDirectContext.h>
#include <ganesh/SkSurfaceGanesh.h>
#include <ganesh/mtl/GrMtlBackendContext.h>
#include <ganesh/mtl/GrMtlDirectContext.h>

namespace cycfi::artist::test
{
   namespace
   {
      GrDirectContext* make_context()
      {
         id<MTLDevice> device = MTLCreateSystemDefaultDevice();
         if (!device)
            return nullptr;
         id<MTLCommandQueue> queue = [device newCommandQueue];

         GrMtlBackendContext backend{};
         backend.fDevice.retain((__bridge GrMTLHandle) device);
         backend.fQueue.retain((__bridge GrMTLHandle) queue);
         return GrDirectContexts::MakeMetal(backend).release();
      }

      // One context for the run, made on first use: Artist's caches hold
      // textures of it until the end.
      GrDirectContext* context = nullptr;
      bool made = false;

      // A Debug Skia checks at exit that no GPU resource is left. When the
      // run ends, free the GPU side; the caches let go of what remains at
      // exit, with nothing on the GPU to free.
      struct release_gpu : Catch::TestEventListenerBase
      {
         using TestEventListenerBase::TestEventListenerBase;

         void testRunEnded(Catch::TestRunStats const& stats) override
         {
            if (context)
               context->releaseResourcesAndAbandonContext();
            TestEventListenerBase::testRunEnded(stats);
         }
      };

      CATCH_REGISTER_LISTENER(release_gpu)
   }

   sk_sp<SkSurface> gpu_surface(int width, int height)
   {
      if (!made)
      {
         context = make_context();
         made = true;
      }
      if (!context)
         return nullptr;
      return SkSurfaces::RenderTarget(
         context, skgpu::Budgeted::kNo
       , SkImageInfo::MakeN32Premul(width, height));
   }
}
