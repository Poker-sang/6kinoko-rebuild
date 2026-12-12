#include "kinoko/texture_store.h"
#include "kinoko/legacy_memory.hpp"
#include "kinoko/legacy_string.hpp"
#include "kinoko/string_layout.h"
#include "kinoko/string_font.h"
#include "kinoko/act_layout_records.hpp"
#include "kinoko/string_atlas_records.hpp"
#include "kinoko/string_font_renderer_records.hpp"
#include <algorithm>
#include <climits>
#include <cstdlib>
#include <memory>
#include <new>
#include <string>
#include <vector>


namespace {
using kinoko::legacy::StringView;

// 445230 / 423F00: the original assignment copies pixel pointers, not pixel
// buffers. Keep that ownership contract; atlas compaction is not a deep clone.
void assign_renderer(void* out, const void* in) {
    if (out == in) return;
    using Renderer = kinoko::text::FontRendererRecord;
    const kinoko::native::RecordView<Renderer> target(out), source(const_cast<void*>(in));
    std::memcpy(out, in, offsetof(Renderer, pixel_owner));
    kinoko_string_font_copy_pixels(out, const_cast<void*>(in));
    target.set(&Renderer::color, source.get(&Renderer::color));
    std::memcpy(target.bytes(&Renderer::state364), source.bytes(&Renderer::state364), 2);
    StringView(target.bytes(&Renderer::label)).assign(StringView(source.bytes(&Renderer::label)), 0, UINT32_MAX);
    // Assignment skips the first four bytes of this opaque tail (445230).
    std::memcpy(target.bytes(&Renderer::state392) + 4, source.bytes(&Renderer::state392) + 4, 8);
}

// 40ED40 receives its renderer in ESI. The old C signature lost it entirely.
void destroy_renderer(void* renderer) {
    kinoko_string_font_destroy_pixels(renderer);
    using Renderer = kinoko::text::FontRendererRecord;
    using StringRecord = kinoko::legacy::StringRecord;
    const kinoko::native::RecordView<Renderer> record(renderer);
    std::free(record.get(&Renderer::bitmap));
    record.set(&Renderer::bitmap, static_cast<void*>(nullptr));
    const auto label = record.view(&Renderer::label);
    StringView(label.data()).destroy();
    label.set(&StringRecord::capacity, uint32_t{15});
    label.set(&StringRecord::length, uint32_t{0});
    label.bytes(&StringRecord::characters)[0] = 0;
}
struct Atlas {
    using Record = kinoko::text::AtlasLifecycle;
    alignas(4) unsigned char bytes[sizeof(Record)];
    kinoko::native::RecordView<Record> view() { return kinoko::native::RecordView<Record>(bytes); }
    Atlas() {
        kinoko_string_font_construct(view().bytes(&Record::renderer));
        view().set(&Record::last_glyph_id, int32_t{-1});
        view().set(&Record::references, int32_t{0});
        view().set(&Record::texture, int32_t{0});
    }
    Atlas(const Atlas& other) : Atlas() { *this = other; }
    Atlas& operator=(const Atlas& other) {
        if (this == &other) return *this;
        std::copy_n(other.bytes, offsetof(Record, renderer), bytes);
        assign_renderer(view().bytes(&Record::renderer), other.bytes + offsetof(Record, renderer));
        std::copy_n(other.bytes + offsetof(Record, texture), sizeof(Record) - offsetof(Record, texture),
                    view().bytes(&Record::texture));
        return *this;
    }
    ~Atlas() { destroy_renderer(view().bytes(&Record::renderer)); }
};
static_assert(sizeof(Atlas)==436);
using Atlases=std::vector<Atlas>;
using LayoutRecord=kinoko::act::StringLayoutRecord;
Atlases* atlases(KinokoStringLayout* layout) {
    const kinoko::native::RecordView<LayoutRecord> record(layout);
    return static_cast<Atlases*>(record.get(&LayoutRecord::atlas_owner));
}
void set_atlases(KinokoStringLayout* layout,Atlases* value) {
    const kinoko::native::RecordView<LayoutRecord> record(layout);
    record.set(&LayoutRecord::atlas_owner,static_cast<void*>(value));
}

void destroy_storage(KinokoStringLayout* layout) {
    kinoko_string_queue_destroy(layout);
    delete atlases(layout);
    set_atlases(layout, nullptr);
    const kinoko::native::RecordView<LayoutRecord> text(layout);
    // Original 43EA10 releases face, pending and displayed text in that order.
    for (auto member : {&LayoutRecord::face, &LayoutRecord::pending, &LayoutRecord::text})
        StringView(text.bytes(member)).destroy();
}

}

// 441250: VC8 deque<256-byte glyph sprite> has one sprite per block. Its
// proxy/map/map-size/first/size fields start at CStringLayout+176.
extern "C" int32_t kinoko_string_prune_atlases(KinokoStringLayout* receiver) {
    auto* layout=receiver;
    int32_t minimum=INT_MAX;
    const uint32_t count=kinoko_string_queue_size(layout);
    for(uint32_t i=0;i<count;++i) {
        auto* sprite=kinoko_string_queue_at(layout, i);
        minimum=(std::min)(minimum,kinoko::native::RecordView<kinoko::act::StringGlyphRecord>(sprite).get(&kinoko::act::StringGlyphRecord::id));
    }
    auto& pages=*atlases(layout);
    for(size_t i=0;i<pages.size();) {
        auto* atlas=pages[i].bytes;
        const kinoko::native::RecordView<kinoko::text::AtlasLifecycle> lifetime(atlas);
        if(lifetime.get(&kinoko::text::AtlasLifecycle::last_glyph_id)>=minimum ||
           lifetime.get(&kinoko::text::AtlasLifecycle::references)>0) { ++i;continue; }
        kinoko_texture_release(lifetime.get(&kinoko::text::AtlasLifecycle::texture));
        pages.erase(pages.begin()+i);
        i=0;
    }
    return 1;
}

// 4410C0 rebuilds the pending byte string and discards glyph sprites. It does
// not rasterize text here: later update consumes stBackQueue using CharNextA.
extern "C" int32_t kinoko_string_rebuild_queue(KinokoStringLayout* receiver) {
    auto* layout=receiver;
    const kinoko::native::RecordView<kinoko::act::StringLayoutRecord> record(receiver);
    StringView text(record.bytes(&kinoko::act::StringLayoutRecord::text));
    StringView queue(record.bytes(&kinoko::act::StringLayoutRecord::pending));
    std::string pending(text.data(),text.length());
    pending.append(queue.data(),queue.length());
    text.assign("",0);
    queue.assign("",0);
    using Layout=kinoko::act::StringLayoutRecord;
    record.set(&Layout::rebuild,uint8_t{1});
    record.set(&Layout::cursor_x,0);
    record.set(&Layout::cursor_y,0);
    record.set(&Layout::line_height,record.get(&Layout::font_height));
    record.set(&Layout::maximum_width,0);
    // Original passes the concatenated buffer through strlen (441160).
    queue.append(pending.c_str(),static_cast<uint32_t>(std::strlen(pending.c_str())));
    const uint32_t count=kinoko_string_queue_size(layout);
    for(uint32_t i=0;i<count;++i) {
        auto* sprite=kinoko_string_queue_at(layout, i);
        const auto glyph=kinoko::native::RecordView<kinoko::act::StringGlyphRecord>(sprite);
        auto* atlas=glyph.get(&kinoko::act::StringGlyphRecord::atlas);
        if(atlas) {
            const kinoko::native::RecordView<kinoko::text::AtlasLifecycle> lifetime(atlas);
            lifetime.set(&kinoko::text::AtlasLifecycle::references,
                lifetime.get(&kinoko::text::AtlasLifecycle::references)-1);
        }
    }
    kinoko_string_drop_queue_storage(layout);
    return kinoko_string_prune_atlases(receiver);
}

// 43E890 ends at 43EA0F. RetDec erroneously included 43EA10's destructor
// after its allocation-failure throw and lost the constructor's ECX receiver.
extern "C" KinokoStringLayout* kinoko_construct_string_layout(KinokoStringLayout* layout) {
    if (!layout) return nullptr;
    using Layout=kinoko::act::StringLayoutRecord;
    using StringRecord=kinoko::legacy::StringRecord;
    const kinoko::native::RecordView<Layout> text(layout);
    text.set(&Layout::methods,kinoko_string_layout_methods());
    for (auto member : {&Layout::text, &Layout::pending, &Layout::face}) {
        const kinoko::native::RecordView<StringRecord> value(text.bytes(member));
        value.set(&StringRecord::capacity, uint32_t{15});
        value.set(&StringRecord::length, uint32_t{0});
        value.bytes(&StringRecord::characters)[0] = 0;
    }
    text.set(&Layout::atlas_owner,static_cast<void*>(nullptr));
    // Original constructor clears only the first two atlas spare words and
    // four deque spare words; the remaining bytes are not assigned.
    std::memset(text.bytes(&Layout::atlas_slots),0,2*sizeof(uint32_t));
    text.set(&Layout::glyph_owner,static_cast<void*>(nullptr));
    std::memset(text.bytes(&Layout::glyph_slots),0,4*sizeof(uint32_t));
    try {
        auto pages = std::make_unique<Atlases>();
        kinoko_string_queue_construct(layout);
        set_atlases(layout, pages.release());
    } catch (...) {
        return nullptr;
    }
    // Original CP932 face name, 13 bytes before its NUL terminator.
    static const char face[]="\x82\x6c\x82\x72\x20\x83\x53\x83\x56\x83\x62\x83\x4e";
    const StringView name(text.bytes(&Layout::face));
    name.assign(face, sizeof(face) - 1);
    if (name.length() != sizeof(face) - 1) {
        destroy_storage(layout);
        return nullptr;
    }
    text.set(&Layout::alpha,1.0f);
    text.set(&Layout::layer,static_cast<KinokoActLayer*>(nullptr));
    text.set(&Layout::blend,1);
    text.set(&Layout::scale_x,1.0f);
    text.set(&Layout::scale_y,1.0f);
    text.set(&Layout::base_red,255);
    text.set(&Layout::base_green,255);
    text.set(&Layout::base_blue,255);
    text.set(&Layout::font_height,16);
    text.set(&Layout::font_weight,1);
    text.set(&Layout::red,0);
    text.set(&Layout::green,0);
    text.set(&Layout::blue,0);
    text.set(&Layout::character_space,0);
    text.set(&Layout::line_space,2);
    text.set(&Layout::edge,uint8_t{0});
    text.set(&Layout::alignment,0);
    text.set(&Layout::wrap_width,-1);
    text.set(&Layout::origin_x,0);
    text.set(&Layout::origin_y,0);
    text.set(&Layout::rebuild,uint8_t{0});
    text.set(&Layout::cursor_y,0);
    text.set(&Layout::cursor_x,0);
    text.set(&Layout::line_height,16);
    text.set(&Layout::maximum_width,0);
    return layout;
}

extern "C" void kinoko_clear_string_layout(KinokoStringLayout* layout) {
    using Layout=kinoko::act::StringLayoutRecord;
    const kinoko::native::RecordView<Layout> text(layout);
    text.set(&Layout::methods,kinoko_string_layout_methods());
    StringView(text.bytes(&Layout::text)).assign("",0);
    StringView(text.bytes(&Layout::pending)).assign("",0);
    kinoko_string_rebuild_queue(layout);
    kinoko_string_prune_atlases(layout);
    destroy_storage(layout);
}

extern "C" KinokoStringLayout* __fastcall kinoko_method_delete_string_layout(KinokoStringLayout* object,void*,unsigned char flags) {
    if(flags&2) {
        auto* bytes=reinterpret_cast<unsigned char*>(object);
        const uint32_t count=kinoko::legacy::load<uint32_t>(bytes-sizeof(uint32_t));
        for (uint32_t i = count; i > 0; --i) {
            auto* element = bytes + (i - 1) * sizeof(LayoutRecord);
            kinoko_clear_string_layout(reinterpret_cast<KinokoStringLayout*>(element));
        }
        if(flags&1) std::free(bytes-sizeof(uint32_t));
        return reinterpret_cast<KinokoStringLayout*>(bytes-sizeof(uint32_t));
    }
    kinoko_clear_string_layout(object);
    if(flags&1) std::free(object);
    return object;
}

// Glyph pointers remain borrowed, including across original atlas relocation.
extern "C" void* kinoko_string_append_atlas(KinokoStringLayout* layout) {
    auto& pages = *atlases(layout);
    if (pages.size() == pages.max_size()) return nullptr;
    try {
        return pages.emplace_back().bytes;
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
}
extern "C" void kinoko_string_discard_empty_atlas(KinokoStringLayout* layout) {
    auto& pages = *atlases(layout);
    if (pages.empty()) return;
    const auto last = pages.back().view();
    if (!last.get(&Atlas::Record::texture) && !last.get(&Atlas::Record::references))
        pages.pop_back();
}
extern "C" uint32_t kinoko_string_atlas_size(KinokoStringLayout* layout) { return static_cast<uint32_t>(atlases(layout)->size()); }
extern "C" void* kinoko_string_atlas_at(KinokoStringLayout* layout,uint32_t index) { return atlases(layout)->at(index).bytes; }

extern "C" KinokoStringLayout* __fastcall kinoko_method_clone_string_layout(KinokoStringLayout* source,void*) {
    if (!source) return nullptr;
    kinoko::legacy::Allocation<KinokoStringLayout> storage(
        static_cast<KinokoStringLayout*>(std::malloc(sizeof(LayoutRecord))));
    auto* out = kinoko_construct_string_layout(storage.get());
    if (!out) return nullptr;
    // 43EC30 immediately drops both copied caches (43EB80). Preserve the
    // reserved space without destroying a shallow copy of the source bitmap.
    const auto dispose = [](KinokoStringLayout* layout) {
        destroy_storage(layout);
        std::free(layout);
    };
    std::unique_ptr<KinokoStringLayout, decltype(dispose)> clone(storage.release(), dispose);
    try {
        atlases(out)->reserve(atlases(source)->size());
    } catch (...) {
        return nullptr;
    }
    using Layout=kinoko::act::StringLayoutRecord;
    const kinoko::native::RecordView<Layout> target(out), origin(source);
    for (auto member : {&Layout::text, &Layout::pending, &Layout::face}) {
        const StringView from(origin.bytes(member)), to(target.bytes(member));
        to.assign(from, 0, UINT32_MAX);
        if (to.length() != from.length() || std::memcmp(to.data(), from.data(), from.length()) != 0)
            return nullptr;
    }
    // Copy the style and tail fields without touching padding or cache owners.
    std::copy_n(origin.bytes(&Layout::font_height), offsetof(Layout, edge) - offsetof(Layout, font_height),
                target.bytes(&Layout::font_height));
    target.set(&Layout::edge,origin.get(&Layout::edge));
    std::copy_n(origin.bytes(&Layout::alignment), offsetof(Layout, atlas_owner) - offsetof(Layout, alignment),
                target.bytes(&Layout::alignment));
    std::copy_n(origin.bytes(&Layout::next_glyph_id), sizeof(Layout) - offsetof(Layout, next_glyph_id),
                target.bytes(&Layout::next_glyph_id));
    return clone.release();
}
extern "C" KinokoStringLayout* __fastcall kinoko_method_destroy_string_layout(KinokoStringLayout* object,void*) {
    return object?kinoko_method_delete_string_layout(object, nullptr, 1):0;
}
extern "C" int32_t kinoko_string_layout_type_identity;
namespace { inline auto string_layout_type_info = &kinoko_string_layout_type_identity; }
extern "C" int32_t __fastcall kinoko_method_string_layout_type(KinokoStringLayout*,void*) {
    return kinoko::legacy::address(string_layout_type_info);
}

