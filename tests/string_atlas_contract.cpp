#include "kinoko/string_font.h"
#include "kinoko/string_layout.h"
#include "kinoko/texture_store.h"
#include "kinoko/act_layout_records.hpp"
#include "kinoko/string_atlas_records.hpp"
#include <deque>
#include <cstdio>
#include <cstdlib>

namespace {
using Layout=kinoko::act::StringLayoutRecord;
using Renderer=void;
std::deque<kinoko::text::AtlasLifecycle> pages;
std::deque<kinoko::act::StringGlyphRecord> glyphs;
int uploads=0;
bool fail_texture = false, fail_glyph = false;
void require(bool ok,const char* message) {
    if(!ok) { std::fprintf(stderr,"%s\n",message); std::abort(); }
}
}

extern "C" {
KinokoTextureSlot kinoko_texture_slots[KINOKO_TEXTURE_CAPACITY]{};
void kinoko_string_font_configure(Renderer*,KinokoStringLayout*) {}
int32_t kinoko_string_font_texture(Renderer*) { return fail_texture ? 0 : 1; }
void kinoko_string_font_upload(Renderer*,int32_t handle,const char* character,int32_t x,int32_t y,int32_t* w,int32_t* h) {
    require(handle == 1, "a failed texture must not reach upload");
    require(++uploads<=20,"glyph retry failed to advance");
    const bool fits=*character!='<' && x+18<=512 && y+16<512;
    const auto extent=kinoko::text::atlas_glyph_extent(fits?18:0,fits?16:0,
        *character=='D',512-x,512-y);
    *w=extent.width; *h=extent.height;
}
uint32_t kinoko_string_atlas_size(KinokoStringLayout*) {
    return static_cast<uint32_t>(pages.size());
}
void* kinoko_string_atlas_at(KinokoStringLayout*,uint32_t i) {
    return &pages.at(i);
}
void* kinoko_string_append_atlas(KinokoStringLayout*) {
    return &pages.emplace_back();
}
void kinoko_string_discard_empty_atlas(KinokoStringLayout*) {
    require(!pages.empty() && !pages.back().texture && !pages.back().references, "only roll back an unused page");
    pages.pop_back();
}
void* kinoko_string_append_glyph(KinokoStringLayout*) {
    return fail_glyph ? nullptr : &glyphs.emplace_back();
}
}

int main() {
    Layout text{};
    text.font_height=16; text.wrap_width=-1;
    auto* layout=reinterpret_cast<KinokoStringLayout*>(&text);
    kinoko_texture_slots[1].width = kinoko_texture_slots[1].height = 512;
    fail_texture = true;
    require(!kinoko_string_add_character(layout,"A") && pages.empty() && !uploads,
        "failed initial texture leaves no page blocking retry");
    fail_texture = false;
    require(!kinoko_string_add_character(layout,"<"),"skipped glyph on an empty page returns");
    require(uploads==1 && kinoko_string_atlas_size(layout)==1,"empty page is tried once");
    fail_glyph = true;
    require(!kinoko_string_add_character(layout,"A") && !pages.back().references &&
            !pages.back().cursor_x && !text.cursor_x && glyphs.empty(),
        "failed glyph append leaves no reference or cursor advance");
    fail_glyph = false;
    require(kinoko_string_add_character(layout,"A")==1 && text.cursor_x==18,"next visible glyph succeeds");
    auto* page=static_cast<kinoko::text::AtlasLifecycle*>(kinoko_string_atlas_at(layout,0));
    page->cursor_x=510;
    require(kinoko_string_add_character(layout,"B")==1 && page->cursor_y==16 && page->cursor_x==18,
        "horizontal exhaustion retries on the next row");
    page->cursor_y=510;
    fail_texture = true;
    require(!kinoko_string_add_character(layout,"C") && pages.size() == 1 &&
            pages.front().references == 2 && glyphs.size() == 2,
        "failed rollover preserves the previous page and its glyphs");
    fail_texture = false;
    require(kinoko_string_add_character(layout,"C")==1 && kinoko_string_atlas_size(layout)==2,
        "vertical exhaustion retries on a new page");
    require(!kinoko_string_add_character(layout,"<") && kinoko_string_atlas_size(layout)==3,
        "skipped glyph after visible text terminates on the first unused page");
    page=static_cast<kinoko::text::AtlasLifecycle*>(kinoko_string_atlas_at(layout,2));
    require(kinoko_string_add_character(layout,"D") && page->cursor_x==19 && page->row_height==17,
        "a fitting outlined glyph includes its border");
    page->cursor_x=505;
    require(kinoko_string_add_character(layout,"D") && page->cursor_y==17 && page->cursor_x==19,
        "an outlined glyph too wide to rasterize retries on the next row");
    const auto short_row=kinoko::text::atlas_glyph_extent(18,16,true,18,32);
    const auto short_column=kinoko::text::atlas_glyph_extent(18,16,true,32,16);
    require(!short_row.width && !short_row.height && !short_column.width && !short_column.height,
        "the outline may not extend beyond the mapped texture region");
    text.cursor_x = 63;
    require(kinoko_string_add_character(layout, "\t") && text.cursor_x == 64 &&
            kinoko_string_add_character(layout, "\t") && text.cursor_x == 128,
        "tabs advance to the next stop even at a column boundary");
    for (int32_t height : {0, -1, INT32_MAX}) {
        text.font_height = height;
        require(!kinoko_string_add_character(layout, "\t") && text.cursor_x == 128,
            "an invalid tab interval leaves the cursor unchanged");
    }
    text.font_height = 16;
    text.cursor_x = INT32_MAX - 1;
    require(!kinoko_string_add_character(layout, "\t") && text.cursor_x == INT32_MAX - 1,
        "a tab past the last representable column cannot wrap the cursor");
    return 0;
}
