#include "kinoko/actor_manager.h"
#include "kinoko/actor_records.hpp"
#include "kinoko/actor_priority.h"
#include "kinoko/actor_pool.h"
#include "kinoko/actor_pool_dispatch.hpp"
#include "kinoko/actor_owner_list.h"
#include "kinoko/actor_methods.h"
#include "kinoko/animation_storage.h"
#include "kinoko/integer_vector.h"
#include "kinoko/native_buffer.h"
#include "kinoko/legacy_memory.hpp"
#include <cstdlib>
#include <new>
#include <climits>

extern "C" int32_t kinoko_collision_dispatch_all(KinokoActorManager *);
namespace {
using namespace kinoko::actor;
using kinoko::native::RecordView;

bool insert_actor(const ManagerView manager, const ActorView actor) {
    auto *entry=kinoko_actor_priority_insert(manager.bytes(&ManagerPrefix::actors),
        reinterpret_cast<KinokoActor *>(actor.data()));
    if (!entry) return false;
    actor.set(&ActorRecord::priority_entry,entry);
    manager.set(&ManagerPrefix::cleanup_pending,uint8_t{1});
    return true;
}
void retire(const ManagerView manager, const ActorView actor) {
    auto *pool=manager.get(&ManagerPrefix::pool);
    pool_methods(pool).retire(pool,actor.get(&ActorRecord::pool_handle));
}
}

// 46B0A0. The global host reserves 512 bytes, beyond the verified prefix.
extern "C" KinokoActorManager *kinoko_actor_manager_construct(KinokoActorManager *manager) {
    if (!manager) return nullptr;
    // Clear only the verified host prefix; never overwrite caller tail storage.
    const ManagerView state(manager);
    state.clear();
    auto* animations = state.bytes(&ManagerPrefix::animations);
    auto* textures = reinterpret_cast<KinokoIntegerVector*>(state.bytes(&ManagerPrefix::textures));
    auto* actors = state.bytes(&ManagerPrefix::actors);
    auto layers = state.get(&ManagerPrefix::render_layers);
    try {
        state.set(&ManagerPrefix::methods, kinoko_actor_owner_methods());
        kinoko_actor_owner_list_construct(manager);
        if (!state.get(&ManagerPrefix::owner_list)) throw std::bad_alloc();
        kinoko::legacy::Allocation<KinokoActorPool> pool(
            static_cast<KinokoActorPool*>(std::calloc(1, KINOKO_ACTOR_POOL_BYTES)));
        if (!pool || !kinoko_actor_pool_construct(pool.get())) throw std::bad_alloc();
        state.set(&ManagerPrefix::pool, pool.release());
        kinoko_animation_lookup_construct(manager);
        if (!state.get(&ManagerPrefix::animation_lookup).owner) throw std::bad_alloc();
        kinoko_animation_list_construct(animations);
        if (!state.get(&ManagerPrefix::animations).head) throw std::bad_alloc();
        kinoko_integer_vector_construct(textures);
        if (!textures->owner) throw std::bad_alloc();
        kinoko_priority_construct(actors);
        if (!state.get(&ManagerPrefix::actors).head) throw std::bad_alloc();
        for (size_t i = 0; i < layers.size(); ++i) {
            layers[i] = static_cast<RenderLayerRecord*>(std::calloc(1, sizeof(RenderLayerRecord)));
            if (!layers[i]) throw std::bad_alloc();
            const RecordView<RenderLayerRecord> view(layers[i]);
            view.set(&RenderLayerRecord::methods, kinoko_actor_render_layer_methods());
            view.set(&RenderLayerRecord::manager, manager);
            view.set(&RenderLayerRecord::index, static_cast<int32_t>(i));
        }
        state.set(&ManagerPrefix::render_layers, layers);
        return manager;
    } catch (const std::bad_alloc&) {
        // The container destroy ports accept empty slots. The base destructor
        // requires a constructed owner list and consumes its pool if present.
        for (auto* layer : layers) std::free(layer);
        kinoko_priority_destroy(actors);
        kinoko_integer_vector_destroy(textures);
        kinoko_animation_list_destroy(animations);
        kinoko_animation_lookup_destroy(manager);
        if (state.get(&ManagerPrefix::owner_list))
            kinoko_method_actor_owner_delete(manager, nullptr, 0);
        state.clear();
        return nullptr;
    }
}

extern "C" int32_t kinoko_actor_manager_initialize(KinokoActorManager *manager) {
    if (!manager) return 0;
    const ManagerView state(manager);
    state.set(&ManagerPrefix::update_mask,int32_t{-1});
    state.set(&ManagerPrefix::iteration_count,int32_t{0});
    while (kinoko_actor_owner_list_size(manager)<512)
        if (!kinoko_actor_owner_list_acquire(manager)) break;
    kinoko_actor_owner_list_clear(manager);
    return 1;
}

extern "C" KinokoActor *kinoko_actor_manager_create(KinokoActorManager *manager,
    const KinokoOwnedObjectWords *callback,float x,float y,float z,
    const KinokoOwnedObjectWords *argument,const void *initial_data) {
    if (!manager) return nullptr;
    const ManagerView state(manager);
    uint32_t handle{};
    auto *pool=state.get(&ManagerPrefix::pool);
    auto *actor=pool_methods(pool).acquire(pool,&handle);
    if (!actor) return nullptr;
    const ActorView view(actor);
    view.set(&ActorRecord::pool_handle,handle);
    view.set(&ActorRecord::owner_references,int32_t{1});
    if (initial_data) kinoko_actor_set_init_data(actor,initial_data);
    // The acquired handle is owned by the manager only after insertion.
    if (!kinoko_actor_initialize(actor, manager, callback, x, y, z, argument) ||
        !insert_actor(state, view)) {
        pool_methods(pool).retire(pool, handle);
        return nullptr;
    }
    return actor;
}

extern "C" int32_t kinoko_actor_manager_reindex(KinokoActorManager *manager,KinokoActor *actor) {
    if (!manager || !actor) return 0;
    const ManagerView state(manager);
    const ActorView view(actor);
    auto* entry = view.get(&ActorRecord::priority_entry);
    if (!entry) return insert_actor(state, view);
    reposition_priority(state.bytes(&ManagerPrefix::actors), entry, view.get(&ActorRecord::priority));
    state.set(&ManagerPrefix::cleanup_pending, uint8_t{1});
    return 1;
}

extern "C" void *kinoko_actor_manager_clear_actors(KinokoActorManager *manager) {
    if (!manager) return nullptr;
    const ManagerView state(manager);
    auto* index = state.bytes(&ManagerPrefix::actors);
    for (;;) {
        auto* entry = kinoko_actor_priority_first(index);
        if (entry == state.get(&ManagerPrefix::actors).head) return entry;
        auto* actor = kinoko_actor_priority_value(entry);
        // A nested reset must see only the actors still owned by the index.
        kinoko_actor_priority_erase(index, entry);
        if (!actor) continue;
        const ActorView view(actor);
        view.set(&ActorRecord::priority_entry, static_cast<void*>(nullptr));
        const auto references = view.get(&ActorRecord::owner_references) - 1;
        view.set(&ActorRecord::owner_references, references);
        if (!references) retire(state, view);
    }
}

extern "C" void *kinoko_actor_manager_reset(KinokoActorManager *manager) {
    if (!manager) return nullptr;
    const ManagerView state(manager);
    state.set(&ManagerPrefix::iteration_count,int32_t{0});
    auto *result=kinoko_actor_manager_clear_actors(manager);
    state.set(&ManagerPrefix::cleanup_pending,uint8_t{1});
    return result;
}

namespace {
bool reserve_iteration(const ManagerView& state, int32_t count) {
    // A previous attempt may have grown only one of the two buffers.
    constexpr int32_t slot_bytes = sizeof(KinokoActor*);
    if (count <= 0 || count > INT32_MAX / (2 * slot_bytes)) return false;
    const auto required = static_cast<uint32_t>(count * slot_bytes);
    for (auto member : {&ManagerPrefix::iteration, &ManagerPrefix::callback_candidates}) {
        const auto buffer = state.get(member);
        const auto begin = reinterpret_cast<uintptr_t>(buffer.begin);
        const auto end = reinterpret_cast<uintptr_t>(buffer.end);
        if (begin && end >= begin && end - begin >= required) continue;
        if (!kinoko_native_buffer_resize(state.bytes(member), required * 2)) return false;
    }
    return true;
}
}

extern "C" int32_t kinoko_actor_manager_refresh(KinokoActorManager *manager) {
    if (!manager) return 0;
    const ManagerView state(manager);
    if (!state.get(&ManagerPrefix::cleanup_pending)) return state.get(&ManagerPrefix::iteration_count);
    auto* index = state.bytes(&ManagerPrefix::actors);
    for (;;) {
        const auto tree = state.get(&ManagerPrefix::actors);
        state.set(&ManagerPrefix::iteration_count, int32_t{0});
        if (!tree.head || !reserve_iteration(state, tree.count)) return 0;

        auto** actors = state.get(&ManagerPrefix::iteration).begin;
        int32_t remaining = tree.count;
        state.set(&ManagerPrefix::iteration_count, remaining);
        int32_t count = 0, back = 0, middle = 0, front = 0;
        bool restart = false;
        for (auto* entry = kinoko_actor_priority_first(index); entry != tree.head;) {
            auto* actor = kinoko_actor_priority_value(entry);
            const ActorView view(actor);
            // The hook observes the pending actor and the count before retirement.
            actors[count] = actor;
            if (view.get(&ActorRecord::release_pending)) {
                entry = kinoko_actor_priority_erase_next(index, entry);
                view.set(&ActorRecord::priority_entry, static_cast<void*>(nullptr));
                const auto revision = priority_revision(index);
                retire(state, view); // Deferred release leaves owner references unchanged.
                if (state.get(&ManagerPrefix::actors).head != tree.head ||
                    priority_revision(index) != revision ||
                    state.get(&ManagerPrefix::iteration_count) != remaining ||
                    state.get(&ManagerPrefix::iteration).begin != actors) {
                    // The successor, the output buffer or the order may have changed.
                    restart = true;
                    break;
                }
                state.set(&ManagerPrefix::iteration_count, --remaining);
                continue;
            }
            ++count;
            const auto priority = view.get(&ActorRecord::priority);
            back += priority == -1;
            middle += priority < 0xffff;
            front += priority < 0x10000;
            entry = kinoko_actor_priority_next(index, entry);
        }
        if (restart) {
            state.set(&ManagerPrefix::cleanup_pending, uint8_t{1});
            continue;
        }
        const int32_t limits[]{0, back, middle, front, count};
        const auto layers = state.get(&ManagerPrefix::render_layers);
        for (size_t i = 0; i < layers.size(); ++i) {
            if (!layers[i]) continue;
            const RecordView<RenderLayerRecord> layer(layers[i]);
            if (i) layer.set(&RenderLayerRecord::begin, limits[i]);
            layer.set(&RenderLayerRecord::end, limits[i + 1]);
        }
        state.set(&ManagerPrefix::cleanup_pending, uint8_t{0});
        return count;
    }
}

extern "C" int32_t kinoko_actor_activate(KinokoActor *actor,KinokoCamera *camera,float extent) {
    if (!actor) return 0;
    const ActorView view(actor);
    if (view.get(&ActorRecord::registration_flag20)) return 0;
    if (camera) {
        const auto a=view.get(&ActorRecord::world_bounds);
        const auto b=RecordView<CameraBoundsRecord>(camera).get(&CameraBoundsRecord::bounds);
        if (!(a.left<=b.right+extent && b.left-extent<=a.right && b.bottom+extent>=a.top && a.bottom>=b.top-extent)) return 0;
    }
    view.set(&ActorRecord::active,uint8_t{1});
    return 1;
}

extern "C" int32_t kinoko_actor_manager_update(KinokoActorManager *manager,KinokoCamera *camera) {
    kinoko_actor_manager_refresh(manager);
    if (!manager) return 0;
    kinoko_collision_dispatch_all(manager);
    kinoko_actor_manager_refresh(manager);
    const ManagerView state(manager);
    auto **actors=state.get(&ManagerPrefix::iteration).begin;
    // 46423D snapshots the buffer, but 464281 reloads the count and 464276
    // reads the mask for each actor. A callback can change the update mask.
    for (int32_t i=0;actors && i<state.get(&ManagerPrefix::iteration_count);++i) {
        auto *actor=actors[i];
        const ActorView view(actor);
        kinoko_actor_manager_trace_actor(1,actor,camera,state.get(&ManagerPrefix::update_mask));
        if (actor && (view.get(&ActorRecord::active) || kinoko_actor_activate(actor,camera,64.0f)) &&
            (view.get(&ActorRecord::update_group)&state.get(&ManagerPrefix::update_mask)))
            kinoko_actor_tick(actor);
        kinoko_actor_manager_trace_actor(2,actor,camera,state.get(&ManagerPrefix::update_mask));
    }
    kinoko_actor_manager_refresh(manager);
    kinoko_actor_manager_refresh_collision();
    actors=state.get(&ManagerPrefix::iteration).begin;
    for (int32_t i=0;actors && i<state.get(&ManagerPrefix::iteration_count);++i) {
        auto *actor=actors[i];
        const ActorView view(actor);
        if (actor && view.get(&ActorRecord::active) &&
            (view.get(&ActorRecord::update_group)&state.get(&ManagerPrefix::update_mask)))
            kinoko_actor_motion_host(actor);
        kinoko_actor_manager_trace_actor(3,actor,camera,state.get(&ManagerPrefix::update_mask));
    }
    return state.get(&ManagerPrefix::iteration_count);
}

extern "C" int32_t kinoko_actor_manager_render_layer(KinokoActorManager *manager,KinokoCamera *camera,int32_t layer_index) {
    if (!manager || layer_index<0) return 0;
    const ManagerView state(manager);
    const auto count = state.get(&ManagerPrefix::iteration_count);
    const auto layers = state.get(&ManagerPrefix::render_layers);
    if (count <= 0 || static_cast<size_t>(layer_index) >= layers.size()) return 0;
    auto* layer = layers[layer_index];
    if (!layer) return 0;
    const auto range=RecordView<RenderLayerRecord>(layer).load();
    auto **actors=state.get(&ManagerPrefix::iteration).begin;
    if (!actors || range.begin < 0 || range.end < range.begin || range.end > count) return 0;
    int32_t result=0;
    for (auto i=range.begin;i<range.end;++i)
        if (actors[i]) result=kinoko_actor_render_host(actors[i],camera);
    return result;
}
