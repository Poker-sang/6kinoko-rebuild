#include "kinoko/string_layout.h"
#include "kinoko/act_host.h"
#include "kinoko/act_layout_records.hpp"
#include "kinoko/string_atlas_records.hpp"
#include "kinoko/legacy_string.hpp"
#include <windows.h>
#include <algorithm>
#include <cstring>
#include <deque>
#include <map>
#include <new>

namespace {
using kinoko::legacy::StringView;
using kinoko::render::QuadRecord;
using GlyphRecord = kinoko::act::StringGlyphRecord;
using Layout = kinoko::act::StringLayoutRecord;

struct Glyph {
    alignas(GlyphRecord) unsigned char bytes[sizeof(GlyphRecord)];
    kinoko::render::QuadView quad() noexcept {
        return kinoko::native::RecordView<GlyphRecord>(bytes).view(&GlyphRecord::quad);
    }
    Glyph() {
        quad().set(&QuadRecord::vtable, kinoko_act_host_symbols()->chip_quad_vtable);
        quad().set(&QuadRecord::texture, int32_t{0});
    }
    Glyph(const Glyph& other) : Glyph() { *this = other; }
    Glyph& operator=(const Glyph& other) noexcept {
        // Keep the destination quad's vtable when replicating a sprite.
        constexpr auto quad_start = offsetof(GlyphRecord, quad);
        constexpr auto texture = quad_start + offsetof(QuadRecord, texture);
        std::copy_n(other.bytes, quad_start, bytes);
        std::copy_n(other.bytes + texture, sizeof(bytes) - texture, bytes + texture);
        return *this;
    }
    ~Glyph() { quad().set(&QuadRecord::vtable, kinoko_act_host_symbols()->color_vtable); }
};
static_assert(sizeof(Glyph) == sizeof(GlyphRecord));
static_assert(offsetof(GlyphRecord, atlas) == 252);
struct ReplicaPage {
    std::shared_ptr<void> owner;
    size_t glyphs = 0;
};
using ReplicaPages = std::map<void*, ReplicaPage>;
struct GlyphQueue {
    ReplicaPages borrowed;
    std::deque<Glyph> glyphs;
};
GlyphQueue* storage(KinokoStringLayout* layout) {
    const kinoko::native::RecordView<Layout> record(layout);
    return static_cast<GlyphQueue*>(record.get(&Layout::glyph_owner));
}
void set_storage(KinokoStringLayout* layout,GlyphQueue* value) {
    const kinoko::native::RecordView<Layout> record(layout);
    record.set(&Layout::glyph_owner,static_cast<void*>(value));
}
std::deque<Glyph>& queue(KinokoStringLayout* layout) { return storage(layout)->glyphs; }
void* atlas_of(Glyph& glyph) {
    return kinoko::native::RecordView<GlyphRecord>(glyph.bytes).get(&GlyphRecord::atlas);
}
void adjust_atlas_reference(void* atlas, int delta) {
    if(!atlas) return;
    const kinoko::native::RecordView<kinoko::text::AtlasLifecycle> lifetime(atlas);
    lifetime.set(&kinoko::text::AtlasLifecycle::references,
        lifetime.get(&kinoko::text::AtlasLifecycle::references)+delta);
}
void pop(GlyphQueue& queue, bool front) {
    auto& glyphs = queue.glyphs;
    auto* atlas = atlas_of(front ? glyphs.front() : glyphs.back());
    adjust_atlas_reference(atlas, -1);
    if (front) glyphs.pop_front();
    else glyphs.pop_back();
    const auto page = queue.borrowed.find(atlas);
    if (page != queue.borrowed.end() && !--page->second.glyphs) queue.borrowed.erase(page);
}

ReplicaPages replica_pages(KinokoStringLayout* source) {
    // A copied queue needs one owner per page. External pages stay borrowed.
    ReplicaPages pages;
    for (auto& glyph : queue(source)) {
        if (auto* atlas = atlas_of(glyph)) ++pages[atlas].glyphs;
    }
    for (const auto& [atlas, inherited] : storage(source)->borrowed) {
        const auto page = pages.find(atlas);
        if (page != pages.end()) page->second.owner = inherited.owner;
    }
    const auto count = kinoko_string_atlas_size(source);
    for (uint32_t i = 0; i < count; ++i) {
        const auto page = pages.find(kinoko_string_atlas_at(source, i));
        if (page != pages.end()) page->second.owner = kinoko::text::share_atlas(source, i);
    }
    return pages;
}
}

extern "C" int32_t kinoko_string_push_back(KinokoStringLayout* object,const char* text) {
    if(!text) return 0;
    const kinoko::native::RecordView<Layout> layout(object);
    const StringView pending(layout.bytes(&Layout::pending));
    return pending.append(text, static_cast<uint32_t>(std::strlen(text)));
}
extern "C" int32_t kinoko_string_mark_rebuild(KinokoStringLayout* object) {
    kinoko::native::RecordView<Layout>(object).set(&Layout::rebuild,uint8_t{1});
    return 1;
}
extern "C" int32_t kinoko_string_clear(KinokoStringLayout* object) {
    const kinoko::native::RecordView<Layout> layout(object);
    StringView(layout.bytes(&Layout::text)).clear();
    StringView(layout.bytes(&Layout::pending)).clear();
    layout.set(&Layout::cursor_x,0);
    layout.set(&Layout::cursor_y,0);
    layout.set(&Layout::maximum_width,0);
    layout.set(&Layout::line_height,layout.get(&Layout::font_height));
    return kinoko_string_mark_rebuild(object);
}
extern "C" int32_t kinoko_string_character_bytes(const char* text) {
    return text && *text?static_cast<int32_t>(CharNextA(text)-text):0;
}
extern "C" int32_t kinoko_string_pop(KinokoStringLayout* object,int32_t count,int32_t front) {
    if(count<0) return 0;
    if(!count) return 1;
    auto& q = *storage(object);
    const kinoko::native::RecordView<Layout> layout(object);
    StringView pending(layout.bytes(&Layout::pending));
    if(front) while(count && !q.glyphs.empty()) { pop(q,true);--count; }
    while(count && pending.length()) {
        const uint32_t size=pending.length();
        const char* data=pending.data();
        if(front) {
            // 4406AA subtracts one before the erase end iterator. Preserve the
            // original quirk: an ASCII pending character erases zero bytes.
            const uint32_t bytes=static_cast<uint32_t>(CharNextA(data)-data)-1;
            if (!pending.assign(pending, bytes, UINT32_MAX)) return 0;
        } else {
            const uint32_t bytes=static_cast<uint32_t>(data+size-CharPrevA(data,data+size));
            if (!pending.assign(pending, 0, size - bytes)) return 0;
        }
        --count;
    }
    if(!front) while(count && !q.glyphs.empty()) { pop(q,false);--count; }
    return kinoko_string_prune_atlases(object);
}
extern "C" int32_t kinoko_string_replicate(KinokoStringLayout* object,KinokoStringLayout* source) {
    if (!object || !source) return 0;
    if (source == object) return 1;
    const auto& in = queue(source);
    auto& out = queue(object);
    const auto old_size = out.size();
    try {
        // Both the page map and the deque can allocate. Keep the original
        // references and sprites intact until all new storage is ready.
        auto pages = replica_pages(source);
        while (out.size() < in.size()) out.emplace_back();
        for (size_t i = 0; i < old_size; ++i) adjust_atlas_reference(atlas_of(out[i]), -1);
        while (out.size() > in.size()) out.pop_back();
        std::copy(in.begin(), in.end(), out.begin());
        storage(object)->borrowed.swap(pages);
        for (auto& glyph : out) adjust_atlas_reference(atlas_of(glyph), 1);
        return 1;
    } catch (const std::bad_alloc&) {
        while (out.size() > old_size) out.pop_back();
        return 0;
    }
}

// 442300 appends a default CSpriteEx value into the one-element block deque.
// The original leaves non-vtable/default-texture fields for 404EE0 to fill.
extern "C" void* kinoko_string_append_glyph(KinokoStringLayout* layout) {
    auto& q = queue(layout);
    if (q.size() == q.max_size()) return nullptr;
    try {
        return q.emplace_back().bytes;
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
}

extern "C" void kinoko_string_drop_queue_storage(KinokoStringLayout* object) {
    queue(object).clear();
    storage(object)->borrowed.clear();
}

extern "C" void kinoko_string_queue_construct(KinokoStringLayout* object) noexcept(false) {
    set_storage(object, new GlyphQueue);
}
extern "C" void kinoko_string_queue_destroy(KinokoStringLayout* object) { delete storage(object);set_storage(object,nullptr); }
extern "C" uint32_t kinoko_string_queue_size(KinokoStringLayout* object) { return static_cast<uint32_t>(queue(object).size()); }
extern "C" void* kinoko_string_queue_at(KinokoStringLayout* object,uint32_t index) { return queue(object).at(index).bytes; }
