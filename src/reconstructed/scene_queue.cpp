#include "kinoko/scene_queue.h"
#include "kinoko/application_runtime.hpp"
#include <list>
#include <memory>
#include <new>
#include <utility>

namespace kinoko::application {
namespace {
std::list<Scene*> retired_scenes;
using kinoko::windows::CriticalLock;

void destroy_scene(Scene* scene) {
    scene->methods->destroy(scene, 1);
}

void retire_scene(Scene* scene) {
    std::unique_ptr<Scene, decltype(&destroy_scene)> owner(scene, destroy_scene);
    scene->methods->leave(scene, state.requested_scene);
    {
        CriticalLock lock(&state.scene_lock);
        if (retired_scenes.size() >= 0x3ffffffeu || retired_scenes.size() == retired_scenes.max_size()) return;
        try {
            retired_scenes.push_back(scene);
        } catch (const std::bad_alloc&) {
            // Destroy the scene on this thread after releasing the queue lock.
            return;
        }
        owner.release();
    }
    if (state.retire_event) SetEvent(state.retire_event.get());
}
}
void activate_pending_scene() {
    Scene* previous;
    {
        CriticalLock lock(&state.scene_lock);
        if (!state.pending_scene) return;
        previous = state.scene;
        state.scene = std::exchange(state.pending_scene, nullptr);
    }
    if (previous) retire_scene(previous);
    if (state.scene) state.scene->methods->enter(state.scene, state.current_scene);
    state.current_scene = state.requested_scene;
}
}
extern "C" void kinoko_initialize_scene_queue() {
    kinoko::application::retired_scenes.clear();
}
extern "C" void kinoko_destroy_retired_scenes() {
    using namespace kinoko::application;
    for (;;) {
        Scene* object;
        {
            kinoko::windows::CriticalLock lock(&state.scene_lock);
            if (retired_scenes.empty()) return;
            object = retired_scenes.front();
            retired_scenes.pop_front();
        }
        // A virtual destructor may drain the remaining queue recursively.
        if (object) destroy_scene(object);
    }
}
