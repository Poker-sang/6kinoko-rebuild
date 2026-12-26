#include "kinoko/string_font.h"
#include "kinoko/string_layout.h"
#include "kinoko/texture_store.h"
#include "kinoko/act_layout_records.hpp"
#include "kinoko/string_atlas_records.hpp"
#include "kinoko/act_host.h"
#include "allocation_failure.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
using Layout=kinoko::act::StringLayoutRecord;
using kinoko::test::allocations_before_failure;
int uploads=0;
bool fail_texture = false;
void require(bool ok,const char* message) {
    if(!ok) { std::fprintf(stderr,"%s\n",message); std::abort(); }
}

// Fail each successive allocation, allowing different STL implementations
// to reuse storage retained by an earlier failed attempt.
template<class Operation, class Check>
void check_allocation_failures(Operation operation, Check check_rollback) {
    for (int n = 0; n < 32; ++n) {
        allocations_before_failure = n;
        const bool success = operation() != 0;
        const bool injected = allocations_before_failure == -1;
        allocations_before_failure = -1;
        if (success) {
            require(n && !injected, "retry succeeds after exercising allocation failures");
            return;
        }
        require(injected, "only the injected failure should prevent success");
        check_rollback();
    }
    require(false, "allocation retries must make progress");
}
}

extern "C" {
KinokoTextureSlot kinoko_texture_slots[KINOKO_TEXTURE_CAPACITY]{};
int32_t kinoko_string_layout_type_identity = 0;
const void* kinoko_string_layout_methods() { return nullptr; }
const KinokoActHostSymbols* kinoko_act_host_symbols() {
    static const KinokoActHostSymbols symbols{};
    return &symbols;
}
int32_t kinoko_texture_release(int32_t handle) {
    require(handle == 1, "only successful textures are released");
    return 1;
}
void kinoko_string_font_construct(void* renderer) {
    std::memset(renderer, 0, sizeof(kinoko::text::FontRendererRecord));
}
void kinoko_string_font_destroy_pixels(void*) {}
void kinoko_string_font_configure(void*,KinokoStringLayout*) {}
int32_t kinoko_string_font_texture(void*) { return fail_texture ? 0 : 1; }
void kinoko_string_font_upload(void*,int32_t handle,const char* character,int32_t x,int32_t y,int32_t* w,int32_t* h) {
    require(handle == 1, "a failed texture must not reach upload");
    require(++uploads<=20,"glyph retry failed to advance");
    const bool fits=*character!='<' && x+18<=512 && y+16<512;
    const auto extent=kinoko::text::atlas_glyph_extent(fits?18:0,fits?16:0,
        *character=='D',512-x,512-y);
    *w=extent.width; *h=extent.height;
}
}

int main() {
    Layout text{};
    auto* layout=reinterpret_cast<KinokoStringLayout*>(&text);
    require(kinoko_construct_string_layout(layout) == layout, "construct text layout");
    kinoko_texture_slots[1].width = kinoko_texture_slots[1].height = 512;
    fail_texture = true;
    require(!kinoko_string_add_character(layout,"A") && !kinoko_string_atlas_size(layout) && !uploads,
        "failed initial texture leaves no page blocking retry");
    fail_texture = false;
    require(!kinoko_string_add_character(layout,"<"),"skipped glyph on an empty page returns");
    require(uploads==1 && kinoko_string_atlas_size(layout)==1,"empty page is tried once");
    auto* page=static_cast<kinoko::text::AtlasLifecycle*>(kinoko_string_atlas_at(layout,0));
    allocations_before_failure = 0;
    require(!kinoko_string_add_character(layout,"A") && allocations_before_failure == -1 &&
            !page->references && !page->cursor_x && !text.cursor_x && !kinoko_string_queue_size(layout),
        "failed glyph append leaves no reference or cursor advance");
    require(kinoko_string_add_character(layout,"A")==1 && text.cursor_x==18,"next visible glyph succeeds");
    page->cursor_x=510;
    require(kinoko_string_add_character(layout,"B")==1 && page->cursor_y==16 && page->cursor_x==18,
        "horizontal exhaustion retries on the next row");
    page->cursor_y=510;
    fail_texture = true;
    require(!kinoko_string_add_character(layout,"C") && kinoko_string_atlas_size(layout) == 1 &&
            page->references == 2 && kinoko_string_queue_size(layout) == 2,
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

    Layout copy{};
    auto* replica = reinterpret_cast<KinokoStringLayout*>(&copy);
    require(kinoko_construct_string_layout(replica) && kinoko_string_add_character(replica, "X"),
        "seed the destination with an independent glyph");
    auto* previous = static_cast<kinoko::text::AtlasLifecycle*>(kinoko_string_atlas_at(replica, 0));
    using Glyph = kinoko::act::StringGlyphRecord;
    using Quad = kinoko::render::QuadRecord;
    const kinoko::native::RecordView<Glyph> first(kinoko_string_queue_at(replica, 0));
    const void* original_vtable = &copy;
    first.view(&Glyph::quad).set(&Quad::vtable, original_vtable);
    check_allocation_failures([&] { return kinoko_string_replicate(replica, layout); }, [&] {
        require(kinoko_string_queue_size(replica) == 1 && kinoko_string_queue_at(replica, 0) == first.data() &&
                first.get(&Glyph::atlas) == previous && previous->references == 1 && page->references == 2,
            "failed replication preserves the old glyph and both layouts' page references");
    });
    require(kinoko_string_queue_size(replica) == 5 && !previous->references && page->references == 4,
        "successful retry transfers the glyph references once");
    require(first.view(&Glyph::quad).get(&Quad::vtable) == original_vtable &&
            first.get(&Glyph::atlas) == kinoko_string_atlas_at(layout, 0),
        "replication copies the atlas pointer and keeps the destination vtable");
    allocations_before_failure = 0;
    kinoko_clear_string_layout(replica);
    require(allocations_before_failure == 0 && page->references == 2,
        "destroying the replica needs no allocation and only releases its own glyphs");
    allocations_before_failure = -1;

    const kinoko::legacy::StringView displayed(&text.text), pending(&text.pending);
    constexpr char prefix[] = "displayed text longer than inline storage";
    constexpr char suffix[] = " queued\0omitted";
    require(displayed.assign(prefix, sizeof(prefix) - 1) && pending.assign(suffix, sizeof(suffix) - 1),
        "seed both text buffers");
    const auto cursor = text.cursor_x;
    check_allocation_failures([&] { return kinoko_string_rebuild_queue(layout); }, [&] {
        require(displayed.length() == sizeof(prefix) - 1 && !std::memcmp(displayed.data(), prefix, sizeof(prefix)) &&
                pending.length() == sizeof(suffix) - 1 && !std::memcmp(pending.data(), suffix, sizeof(suffix)),
            "failed rebuild preserves displayed and queued bytes");
        require(text.cursor_x == cursor && kinoko_string_queue_size(layout) == 5 && page->references == 2,
            "failed rebuild preserves the cursor and live atlas");
    });
    require(!displayed.length() && !std::strcmp(pending.data(), "displayed text longer than inline storage queued") &&
            !kinoko_string_queue_size(layout) && !kinoko_string_atlas_size(layout),
        "retry merges text up to the first NUL and releases old pages");
    allocations_before_failure = 0;
    require(!kinoko_string_push_back(layout, prefix) && allocations_before_failure == -1 &&
            !std::strcmp(pending.data(), "displayed text longer than inline storage queued"),
        "failed append is reported and preserves pending text");
    allocations_before_failure = 0;
    require(!kinoko_string_pop(layout, 1, 0) && allocations_before_failure == -1 &&
            !std::strcmp(pending.data(), "displayed text longer than inline storage queued"),
        "failed pop is reported and preserves pending text");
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
    kinoko_clear_string_layout(layout);
    return 0;
}
