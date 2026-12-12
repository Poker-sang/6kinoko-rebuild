#include "kinoko/graphics_device.h"
#include "kinoko/graphics_lock.hpp"
#include "kinoko/string_font.h"
#include "kinoko/string_font_renderer_records.hpp"
#include "kinoko/act_layout_records.hpp"
#include "kinoko/legacy_string.hpp"
#include "kinoko/texture_store.h"
#include "kinoko/com_owner.hpp"
#include <windows.h>
#include <d3d9.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <list>
#include <vector>

extern "C" {
extern char *kinoko_game_window_slot;

HRESULT WINAPI D3DXCreateTexture(IDirect3DDevice9*,UINT,UINT,UINT,DWORD,
                                D3DFORMAT,D3DPOOL,IDirect3DTexture9**);
}
namespace {
using kinoko::legacy::StringView;
using kinoko::text::GlyphExtent;
using Pixels=std::list<void*>;
using Renderer=kinoko::text::FontRendererRecord;
Pixels* pixels(void* renderer) {
    const kinoko::native::RecordView<Renderer> record(renderer);
    return static_cast<Pixels*>(record.get(&Renderer::pixel_owner));
}
void set_pixels(void* renderer,Pixels* value) {
    const kinoko::native::RecordView<Renderer> record(renderer);
    record.set(&Renderer::pixel_owner,static_cast<void*>(value));
}
void clear_pixels(void* r) {
    for(void* value:*pixels(r)) std::free(value);
    pixels(r)->clear();
}
// 40F1C0/40F2E0. Each character creates/selects a font, then restores the DC.
struct FontSession {
    void* r;
    HWND window = reinterpret_cast<HWND>(kinoko_game_window_slot);
    FontSession(const FontSession&) = delete;
    FontSession& operator=(const FontSession&) = delete;
    explicit FontSession(void* renderer):r(renderer) {
        const kinoko::native::RecordView<Renderer> record(r);
        auto font=CreateFontA(record.get(&Renderer::font_height),0,0,0,
            record.get(&Renderer::font_weight),record.get(&Renderer::style284),
            0,0,128,4,0,2,49,reinterpret_cast<char*>(record.bytes(&Renderer::face)));
        record.set(&Renderer::font_handle,static_cast<void*>(font));
        auto dc=GetDC(window);
        record.set(&Renderer::device_context,static_cast<void*>(dc));
        auto previous = dc && font ? SelectObject(dc, font) : nullptr;
        record.set(&Renderer::previous_font,static_cast<void*>(previous));
        TEXTMETRICA metrics{};
        if (dc) GetTextMetricsA(dc,&metrics);
        record.set(&Renderer::ascent,static_cast<int32_t>(metrics.tmAscent));
        record.set(&Renderer::cursor_x,int32_t(record.get(&Renderer::edge))+record.get(&Renderer::margin_left));
        record.set(&Renderer::cursor_y,int32_t(record.get(&Renderer::edge))+record.get(&Renderer::margin_top));
        std::memset(record.bytes(&Renderer::state364), 0, sizeof(uint16_t));
        record.set(&Renderer::gradient,record.get(&Renderer::bitmap));
        clear_pixels(r);
    }
    ~FontSession() {
        clear_pixels(r);
        const kinoko::native::RecordView<Renderer> record(r);
        auto dc=static_cast<HDC>(record.get(&Renderer::device_context));
        auto previous = static_cast<HGDIOBJ>(record.get(&Renderer::previous_font));
        if (previous && previous != HGDI_ERROR) SelectObject(dc, previous);
        if (auto font = static_cast<HFONT>(record.get(&Renderer::font_handle))) DeleteObject(font);
        if (dc) ReleaseDC(window,dc);
        record.set(&Renderer::device_context,static_cast<void*>(nullptr));
        record.set(&Renderer::font_handle,static_cast<void*>(nullptr));
        record.set(&Renderer::previous_font,static_cast<void*>(nullptr));
    }
};
void glyph(void* r,UINT character,uint32_t* output,int32_t& width,int32_t& height) {
    MAT2 transform{};transform.eM11.value=transform.eM22.value=1;
    GLYPHMETRICS metrics{};
    const kinoko::native::RecordView<Renderer> record(r);
    auto dc=static_cast<HDC>(record.get(&Renderer::device_context));
    if (!dc) return;
    const DWORD size=GetGlyphOutlineA(dc,character,GGO_GRAY4_BITMAP,&metrics,0,nullptr,&transform);
    if(size==GDI_ERROR) return;
    const bool has_ink=metrics.gmBlackBoxX && metrics.gmBlackBoxY;
    const int32_t right=has_ink ? static_cast<int32_t>(metrics.gmBlackBoxX)+metrics.gmptGlyphOrigin.x : metrics.gmCellIncX;
    const int32_t bound_width=record.get(&Renderer::bound_width);
    const int32_t bound_height=record.get(&Renderer::bound_height);
    int32_t max_x=right+record.get(&Renderer::cursor_x);
    if(max_x>bound_width) {
        if(!record.get(&Renderer::style286)) return;
        record.set(&Renderer::cursor_x,record.get(&Renderer::margin_left)+record.get(&Renderer::edge));
        record.set(&Renderer::cursor_y,record.get(&Renderer::cursor_y)+
            record.get(&Renderer::font_height)+record.get(&Renderer::line_space));
        max_x=right+record.get(&Renderer::cursor_x);
    }
    const int32_t left=record.get(&Renderer::cursor_x)+metrics.gmptGlyphOrigin.x;
    const int32_t top=record.get(&Renderer::cursor_y)+record.get(&Renderer::ascent)-metrics.gmptGlyphOrigin.y;
    const int32_t max_y=top+static_cast<int32_t>(metrics.gmBlackBoxY);
    if(max_y>=bound_height || max_x>bound_width) return;
    if(size && has_ink) {
        const uint32_t pitch=(size/metrics.gmBlackBoxY)&~3u;
        std::vector<unsigned char> bitmap(size);
        if (GetGlyphOutlineA(dc,character,GGO_GRAY4_BITMAP,&metrics,size,bitmap.data(),&transform) == GDI_ERROR)
            return;
        const int32_t stride=record.get(&Renderer::stride);
        const auto* gradient=static_cast<uint32_t*>(record.get(&Renderer::gradient));
        const auto color=record.get(&Renderer::color);
        for(int32_t y=(std::max)(0,top);y<max_y;++y) {
            const uint32_t rgb=gradient?gradient[(std::max)(0,y-record.get(&Renderer::cursor_y))]:color;
            for(int32_t x=(std::max)(0,left);x<max_x;++x)
                output[y*stride+x]=rgb|((0x0ff00000u*bitmap[(y-top)*pitch+(x-left)])&0xff000000u);
        }
    }
    // FontSession resets accent/ruby before each single-character call, so
    // neither branch of the generic tagged renderer is reachable here.
    record.set(&Renderer::cursor_x,record.get(&Renderer::cursor_x)+
        metrics.gmCellIncX+record.get(&Renderer::character_space));
    width=(std::max)(width,max_x);height=(std::max)(height,max_y);
}
void outline(void* r,const uint32_t* source,uint32_t* destination) {
    const kinoko::native::RecordView<Renderer> record(r);
    const int32_t stride=record.get(&Renderer::stride);
    for(int32_t y=1;y<record.get(&Renderer::bound_height)-1;++y)
        for(int32_t x=1;x<record.get(&Renderer::bound_width)-1;++x) {
            const int32_t i=y*stride+x;
            const uint32_t pixel=source[i],alpha=pixel>>24;
            if(alpha) {
                const uint32_t factor=(std::min)(alpha+33,256u);
                destination[i]=0xff000000u|
                    (((factor*((pixel>>16)&255))>>8)<<16)|
                    (((factor*((pixel>>8)&255))>>8)<<8)|((factor*(pixel&255))>>8);
            } else {
                const uint32_t a=(std::max)({source[i-1]>>24,source[i+1]>>24,
                                            source[i-stride]>>24,source[i+stride]>>24});
                destination[i]=(destination[i]&0x00ffffffu)|(a<<24);
            }
        }
}
}
extern "C" void kinoko_string_font_construct(void* r) {
    // 40EC70 initializes only these members; do not clear unrelated padding.
    const kinoko::native::RecordView<Renderer> record(r);
    record.set(&Renderer::font_weight,400);
    record.set(&Renderer::style284,uint8_t{0});
    record.set(&Renderer::edge,uint8_t{0});
    record.set(&Renderer::style286,uint8_t{0});
    record.set(&Renderer::margin_left,0);
    record.set(&Renderer::margin_top,0);
    record.set(&Renderer::character_space,0);
    record.set(&Renderer::line_space,0);
    std::memset(record.bytes(&Renderer::state352), 0, sizeof(uint32_t));
    for (auto member : {&Renderer::device_context, &Renderer::font_handle,
                        &Renderer::previous_font, &Renderer::destination, &Renderer::gradient})
        record.set(member, static_cast<void*>(nullptr));
    record.set(&Renderer::bitmap,static_cast<void*>(nullptr));
    record.set(&Renderer::setting288,100000);
    const kinoko::native::RecordView<kinoko::legacy::StringRecord> label(record.bytes(&Renderer::label));
    label.set(&kinoko::legacy::StringRecord::length,uint32_t{0});
    label.set(&kinoko::legacy::StringRecord::capacity,uint32_t{15});
    label.bytes(&kinoko::legacy::StringRecord::characters)[0]=0;
    set_pixels(r,new Pixels);
}
extern "C" void kinoko_string_font_configure(void* r,KinokoStringLayout* layout) {
    // 440910/440CA0 preserve the other config bytes and set equal RGB endpoints.
    using Layout=kinoko::act::StringLayoutRecord;
    const kinoko::native::RecordView<Layout> text(layout);
    const kinoko::native::RecordView<Renderer> renderer(r);
    strcpy_s(reinterpret_cast<char*>(renderer.bytes(&Renderer::face)),256,
        StringView(text.bytes(&Layout::face)).data());
    const uint8_t colors[]={static_cast<uint8_t>(text.get(&Layout::red)),
        static_cast<uint8_t>(text.get(&Layout::green)),
        static_cast<uint8_t>(text.get(&Layout::blue))};
    auto* endpoints=renderer.bytes(&Renderer::colors);
    for(int channel=0;channel<3;++channel)
        endpoints[channel*2]=endpoints[channel*2+1]=colors[channel];
    renderer.set(&Renderer::font_height,text.get(&Layout::font_height));
    renderer.set(&Renderer::font_weight,text.get(&Layout::font_weight));
    renderer.set(&Renderer::edge,text.get(&Layout::edge));
    renderer.set(&Renderer::character_space,text.get(&Layout::character_space));
    renderer.set(&Renderer::line_space,text.get(&Layout::line_space));
    renderer.set(&Renderer::color,(uint32_t(endpoints[0])<<16)|
        (uint32_t(endpoints[2])<<8)|endpoints[4]);
    // 40EE30's equal-color branch leaves an existing gradient allocation alone.
    clear_pixels(r);
}
namespace {
GlyphExtent rasterize(void* r, const char* character, uint32_t* destination) {
    const kinoko::native::RecordView<Renderer> record(r);
    const auto stride = record.get(&Renderer::stride);
    const auto width = record.get(&Renderer::bound_width);
    const auto height = record.get(&Renderer::bound_height);
    if (!destination || !character || width <= 0 || height <= 0 || stride < width ||
        uint64_t(stride) * height > SIZE_MAX / sizeof(uint32_t)) return {};
    const bool edge=record.get(&Renderer::edge)!=0;
    std::vector<uint32_t> temporary;
    if (edge) temporary.resize(size_t(stride) * height);
    // Empty input and skipped markup retain their transparent outline cell.
    kinoko::text::GlyphExtent extent{edge,edge};
    {
        FontSession session(r);
        const auto lead=static_cast<unsigned char>(character[0]);
        const bool double_byte=(lead>=0x81 && lead<0xa0)||(lead>=0xe0 && lead<0xff);
        // The '<' tag prefix consumes the rest when no '>' exists (40FDC4).
        // CStringLayout supplies exactly one character, so it never has a tag.
        if(lead && lead!='<' && (!double_byte || character[1])) {
            int32_t w=0,h=0;
            const UINT code=double_byte?(UINT(lead)<<8)|static_cast<unsigned char>(character[1])
                :static_cast<UINT>(static_cast<signed char>(lead));
            glyph(r,code,edge ? temporary.data() : destination,w,h);
            extent=kinoko::text::atlas_glyph_extent(w,h,edge,width,height);
        }
    }
    if (edge && extent.width && extent.height) outline(r,temporary.data(),destination);
    return extent;
}

void store_extent(GlyphExtent extent, int32_t* width, int32_t* height) {
    if(width) *width=extent.width;
    if(height) *height=extent.height;
}
// Pitch is a byte distance between rows and may include driver padding.
class AtlasLock final {
    IDirect3DTexture9* texture_ = nullptr;
    D3DLOCKED_RECT rect_{};
public:
    AtlasLock(IDirect3DTexture9* texture, const RECT* region) {
        if (SUCCEEDED(texture->LockRect(0, &rect_, region, 0))) texture_ = texture;
    }
    AtlasLock(const AtlasLock&) = delete;
    AtlasLock& operator=(const AtlasLock&) = delete;
    ~AtlasLock() { if (texture_) texture_->UnlockRect(0); }

    bool fits(int32_t width, int32_t height) const {
        return texture_ && rect_.pBits && rect_.Pitch > 0 && rect_.Pitch % sizeof(uint32_t) == 0 &&
            stride() >= width && uint64_t(rect_.Pitch) * height <= SIZE_MAX;
    }
    int32_t stride() const { return rect_.Pitch / int32_t(sizeof(uint32_t)); }
    uint32_t* row(int32_t y) const {
        return static_cast<uint32_t*>(rect_.pBits) + size_t(y) * stride();
    }
};

void set_bounds(void* r, int32_t width, int32_t height, int32_t stride) {
    const kinoko::native::RecordView<Renderer> record(r);
    record.set(&Renderer::bound_width, width);
    record.set(&Renderer::bound_height, height);
    record.set(&Renderer::stride, stride);
}
}

extern "C" void kinoko_string_font_rasterize(void* r, const char* character, int32_t* width, int32_t* height) {
    const kinoko::native::RecordView<Renderer> record(r);
    auto* buffer = record.get(record.get(&Renderer::edge) ? &Renderer::destination : &Renderer::output);
    try {
        store_extent(rasterize(r, character, static_cast<uint32_t*>(buffer)), width, height);
    } catch (...) {
        store_extent({}, width, height);
    }
}

extern "C" int32_t kinoko_string_font_texture(void* r) {
    constexpr int32_t size = 512;
    kinoko::ComOwner<IDirect3DTexture9> texture;
    {
        kinoko::graphics::Lock lock;
        if (FAILED(D3DXCreateTexture(kinoko_graphics.device, size, size, 1, 0,
            D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, texture.put())) || !texture) return 0;
    }
    try {
        kinoko::graphics::Lock lock;
        D3DSURFACE_DESC description{};
        if (FAILED(texture->GetLevelDesc(0, &description)) || description.Format != D3DFMT_A8R8G8B8 ||
            description.Width < size || description.Height < size) return 0;
        AtlasLock page(texture.get(), nullptr);
        if (!page.fits(size, size)) return 0;
        for (int32_t row = 0; row < size; ++row)
            std::fill_n(page.row(row), size, 0u);
        set_bounds(r, size, size, page.stride());
        rasterize(r, "", page.row(0));
    } catch (...) {
        return 0;
    }
    const int32_t handle = kinoko_texture_register(texture.get(), size, size);
    if (handle) texture.detach();
    return handle;
}

extern "C" void kinoko_string_font_upload(void* r, int32_t handle, const char* character,
                                          int32_t x, int32_t y, int32_t* width, int32_t* height) {
    store_extent({}, width, height);
    if (handle <= 0 || handle >= KINOKO_TEXTURE_CAPACITY || x < 0 || y < 0) return;
    auto* texture = static_cast<IDirect3DTexture9*>(kinoko_texture_slots[handle].texture);
    if (!texture) return;

    kinoko::graphics::Lock lock;
    D3DSURFACE_DESC description{};
    if (FAILED(texture->GetLevelDesc(0, &description)) || description.Format != D3DFMT_A8R8G8B8 ||
        description.Width > INT32_MAX || description.Height > INT32_MAX ||
        UINT(x) >= description.Width || UINT(y) >= description.Height) return;
    const RECT region{x, y, static_cast<LONG>(description.Width), static_cast<LONG>(description.Height)};
    const int32_t columns = region.right - x, rows = region.bottom - y;
    AtlasLock page(texture, &region);
    if (!page.fits(columns, rows)) return;
    try {
        std::vector<uint32_t> pixels(size_t(rows) * columns);
        set_bounds(r, columns, rows, columns);
        const auto extent = rasterize(r, character, pixels.data());
        for (int32_t row = 0; row < extent.height; ++row)
            std::copy_n(pixels.data() + row * columns, extent.width, page.row(row));
        store_extent(extent, width, height);
    } catch (...) {
        // The layout retries a zero extent on a new row or page.
        return;
    }
}

extern "C" void kinoko_string_font_copy_pixels(void* out,void* in) {
    // Original list assignment copies borrowed pixel pointers. It destroys old
    // list nodes without releasing their pointed-to allocations.
    *pixels(out)=*pixels(in);
}
extern "C" void kinoko_string_font_destroy_pixels(void* renderer) {
    clear_pixels(renderer);delete pixels(renderer);set_pixels(renderer,nullptr);
}

