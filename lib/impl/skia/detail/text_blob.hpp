/*=============================================================================
   Copyright (c) 2016-2023 Joel de Guzman

   Distributed under the MIT License [ https://opensource.org/licenses/MIT ]
=============================================================================*/
#if !defined(ARTIST_SKIA_TEXT_BLOB_JANUARY_1_2027)
#define ARTIST_SKIA_TEXT_BLOB_JANUARY_1_2027

#include <SkFont.h>
#include <SkTextBlob.h>
#include <string_view>

namespace cycfi::artist::detail
{
   // Text in font, where each character the font does not have is taken
   // from a font the system finds that has it, as Quartz 2D and Direct2D
   // do. Text that font has all of is made and measured as before.
   sk_sp<SkTextBlob> make_text_blob(SkFont const& font, std::string_view utf8);
   float             measure_text(SkFont const& font, std::string_view utf8);
}

#endif
