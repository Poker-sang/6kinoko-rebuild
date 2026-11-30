#pragma once
#include <stdint.h>
#include "kinoko/string_layout.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Internal CStringLayout atlas path. Input is one CharNextA character (or
   empty for atlas initialization), not the generic rich-text renderer. */
void kinoko_string_font_copy_pixels(void* destination, void* source);
void kinoko_string_font_destroy_pixels(void* renderer);
void kinoko_string_font_construct(void* renderer);
void kinoko_string_font_configure(void* renderer, KinokoStringLayout* layout);
void kinoko_string_font_rasterize(void* renderer, const char *character,
                                 int32_t *width, int32_t *height);
int32_t kinoko_string_font_texture(void* renderer);
void kinoko_string_font_upload(void* renderer, int32_t handle,
                              const char *character, int32_t x, int32_t y,
                              int32_t *width, int32_t *height);
#ifdef __cplusplus
}

namespace kinoko::text {
struct GlyphExtent { int32_t width, height; };

// A rasterizer reports zero extent when the glyph does not fit this region.
inline GlyphExtent atlas_glyph_extent(int32_t width, int32_t height, bool edge,
                                     int32_t available_width, int32_t available_height) {
    if ((!width && !height) || width > available_width - int(edge) ||
        height > available_height - int(edge)) return {};
    return {width + int(edge), height + int(edge)};
}
}
#endif
