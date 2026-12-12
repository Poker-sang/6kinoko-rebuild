#include "kinoko/game_host.h"
#include "kinoko/base_utilities.h"
#include "kinoko/application.h"
#include "kinoko/file_io.h"
#include "kinoko/render_target.h"
#include "kinoko/timer_events.h"
#include "kinoko/map_manager.h"
#include "kinoko/scene_operations.h"
#include "kinoko/graphics_device.h"
#include "kinoko/renderer.h"
#include "kinoko/stage_cleanup.h"
#include "kinoko/legacy_memory.hpp"
#include <array>
#include <new>
extern "C" {
void kinoko_trace(const char*);
void kinoko_trace_i32(const char*, int32_t);
}
// The original CRT constructs these globals before WinMain; the replacement
// entry constructs them explicitly before opening the three archives. The
// borrowed identities remain in the legacy host's global storage.
extern "C" int32_t kinoko_runtime_initialize_objects(const KinokoRuntimeBootSymbols* symbols) {
    static bool platform_ready = false;
    static size_t registered = 0;
    static bool map_constructed = false;
    static bool initialized = false;
    if (initialized) return 1;
    if (!symbols || !symbols->map || !symbols->actors || !symbols->render_layer_owner_slot) return 0;
    // A failed allocation can be retried. Never reconstruct the graphics lock
    // or register a second cleanup for an owner that is already live.
    if (!platform_ready) {
        kinoko_graphics_initialize_runtime();
        kinoko_renderer_construct(symbols->renderer_methods);
        kinoko_initialize_texture_cache();
        kinoko_archive_initialize();
        platform_ready = true;
    }
    static constexpr auto cleanups = std::array{
        kinoko_register_stage_list_cleanup, kinoko_register_render_queue_cleanup,
        kinoko_register_sound_tree_cleanup
    };
    while (registered < cleanups.size()) {
        if (cleanups[registered]() != 0) return 0;
        ++registered;
    }
    if (!map_constructed) {
        kinoko_application_construct();
        try {
            kinoko_frame_timer_initialize();
        } catch (const std::bad_alloc&) {
            return 0;
        }
        if (!kinoko_map_manager_construct(symbols->map)) {
            kinoko_trace("map-manager:init-failed");
            return 0;
        }
        map_constructed = true;
        kinoko_trace_i32("map-manager:sentinel",
            kinoko::legacy::address(kinoko_map_manager_containers(symbols->map)));
    }
    if (!kinoko_actor_manager_construct(symbols->actors)) {
        kinoko_trace("actor-manager:construct-failed");
        return 0;
    }
    *symbols->render_layer_owner_slot = symbols->actors;
    kinoko_actor_trace_render_layers(symbols->actors);
    initialized = true;
    return 1;
}
