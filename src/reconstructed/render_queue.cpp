#include "kinoko/render_queue.h"
#include "kinoko/camera.h"
#include "kinoko/legacy_memory.hpp"
#include <list>
#include <new>

namespace {
// 46A210 appends every borrowed layer; duplicates and insertion order matter.
using DrawLayer = int32_t (__thiscall *)(KinokoRenderLayer*, KinokoCamera*);
struct LayerMethods { DrawLayer draw; };
std::list<KinokoRenderLayer*> layers;
uint32_t clear_count = 0;
}
extern "C" void kinoko_initialize_render_queue(void) { kinoko_clear_render_queue(); }
extern "C" void* kinoko_render_queue_identity(void) { return &layers; }
extern "C" void* kinoko_render_queue_first(void) {
    return layers.empty() ? static_cast<void*>(&layers) : &layers.front();
}
extern "C" int32_t kinoko_render_queue_size(void) { return static_cast<int32_t>(layers.size()); }
extern "C" void* kinoko_clear_render_queue(void) {
    layers.clear();
    ++clear_count;
    return &layers;
}
extern "C" void *kinoko_render_queue_append(KinokoRenderLayer *object) {
    if (layers.size() == layers.max_size()) return nullptr;
    try {
        layers.push_back(object);
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
    return &layers.back();
}
extern "C" void kinoko_draw_render_queue(KinokoCamera* camera) {
    const auto initial_clear_count = clear_count;
    for (auto* object : layers) {
        if (!object) continue;
        const auto* methods = kinoko::legacy::load<const LayerMethods*>(object);
        if (methods && methods->draw) methods->draw(object, camera);
        // A callback can clear and repopulate the list. Its old iterator is invalid.
        if (clear_count != initial_clear_count) break;
    }
}
