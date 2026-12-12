#include "kinoko/actor_pool.h"
#include "kinoko/actor_lifecycle.h"
#include "kinoko/legacy_memory.hpp"
#include "kinoko/actor_records.hpp"
#include <windows.h>
#include <cstdlib>
#include <memory>
#include <new>
#include <vector>

namespace {
constexpr uint32_t max_slots = 1u << 16;
constexpr uint32_t slot_mask = max_slots - 1;
struct Slot {
    KinokoActor* actor;
    uint32_t generation;
    uint32_t next_free = max_slots;
};
struct Pool {
    std::vector<Slot> slots;
    uint32_t first_free = max_slots;
    uint32_t generation = 0;

    KinokoActor* lookup(uint32_t handle) const noexcept {
        const auto index = handle & slot_mask;
        const auto expected = handle >> 16;
        if (!expected || index >= slots.size()) return nullptr;
        const auto& slot = slots[index];
        return slot.generation == expected ? slot.actor : nullptr;
    }
};
struct PoolHost {
    const void *methods;
    Pool *state;
    std::array<unsigned char,44> unknown8;
    CRITICAL_SECTION lock;
    uint32_t unknown76;
};
static_assert(sizeof(PoolHost) == KINOKO_ACTOR_POOL_BYTES && offsetof(PoolHost, lock) == 52);
using PoolView=kinoko::native::RecordView<PoolHost>;
PoolView host(KinokoActorPool* manager) { return PoolView(manager); }
Pool& pool(KinokoActorPool* manager) { return *host(manager).get(&PoolHost::state); }
struct Lock {
    CRITICAL_SECTION* section;
    explicit Lock(KinokoActorPool* manager) : section(reinterpret_cast<CRITICAL_SECTION *>(host(manager).bytes(&PoolHost::lock))) {
        EnterCriticalSection(section);
    }
    ~Lock() { LeaveCriticalSection(section); }
};
void destroy_actor(KinokoActor *actor, unsigned char flags) {
    using Delete = KinokoActor* (__thiscall *)(KinokoActor*, unsigned char);
    auto method = kinoko::legacy::load<Delete>(kinoko::actor::ActorView(actor).get(&kinoko::actor::ActorRecord::vtable));
    method(actor, flags);
}
}

extern "C" KinokoActorPool *kinoko_actor_pool_construct(KinokoActorPool *receiver) {
    if (!receiver) return nullptr;
    std::unique_ptr<Pool> state(kinoko::legacy::try_new<Pool>());
    if (!state) return nullptr;
    const auto view = host(receiver);
    InitializeCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(view.bytes(&PoolHost::lock)));
    view.set(&PoolHost::methods, kinoko_actor_pool_methods());
    view.set(&PoolHost::state, state.release());
    return receiver;
}

// Original 46AB10: publish the packed handle before constructing a new Actor;
// reuse the most recently retired slot, updating its generation before reset.
extern "C" KinokoActor* kinoko_actor_pool_acquire(KinokoActorPool* manager, uint32_t* output) {
    if (!manager || !output) return nullptr;
    Lock lock(manager);
    auto& state = pool(manager);
    auto index = state.first_free;
    if (index == max_slots) {
        *output = 0;
        if (state.slots.size() >= max_slots) return nullptr;
        index = static_cast<uint32_t>(state.slots.size());
        kinoko::legacy::Allocation<KinokoActor> storage(
            static_cast<KinokoActor*>(std::malloc(sizeof(kinoko::actor::ActorRecord))));
        if (!storage) return nullptr;
        try {
            state.slots.push_back({storage.get(), 0});
        } catch (const std::bad_alloc&) {
            return nullptr;
        }
        storage.release();
    } else {
        state.first_free = state.slots[index].next_free;
    }
    if (++state.generation > slot_mask) state.generation = 1;
    auto& slot = state.slots[index];
    slot.generation = state.generation;
    *output = index | (slot.generation << 16);
    return kinoko_actor_construct(slot.actor);
}

extern "C" KinokoActor* __fastcall kinoko_method_lookup_actor(KinokoActorPool* manager, void*, uint32_t handle) {
    if (!manager) return nullptr;
    Lock lock(manager);
    return pool(manager).lookup(handle);
}

extern "C" int32_t kinoko_actor_pool_retire(KinokoActorPool* manager, uint32_t handle) {
    if (!manager) return 0;
    Lock lock(manager);
    auto& state = pool(manager);
    auto* actor = state.lookup(handle);
    if (!actor) return 0;
    const auto index = handle & slot_mask;
    state.slots[index].generation = 0;
    // Release hooks may reenter the pool and grow the vector. The slot is
    // invalid during destruction and becomes reusable only on return.
    destroy_actor(actor, 0);
    state.slots[index].next_free = state.first_free;
    state.first_free = index;
    return 1;
}

extern "C" int32_t __fastcall kinoko_method_actor_pool_count(KinokoActorPool* manager, void*) {
    if (!manager) return 0;
    Lock lock(manager);
    return static_cast<int32_t>(pool(manager).slots.size());
}
extern "C" KinokoActorPool* __fastcall kinoko_method_actor_pool_base_delete(KinokoActorPool* manager, void*, unsigned char flags) {
    host(manager).set(&PoolHost::methods, kinoko_actor_pool_base_methods());
    if (flags & 1) std::free(manager);
    return manager;
}
extern "C" KinokoActorPool* __fastcall kinoko_method_actor_pool_delete(KinokoActorPool* manager, void*, unsigned char flags) {
    const auto view = host(manager);
    auto* state = view.get(&PoolHost::state);
    // 46A450 visits every allocated slot, including recycled ones.
    for (size_t index = 0; index < state->slots.size(); ++index)
        destroy_actor(state->slots[index].actor, 1);
    DeleteCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(view.bytes(&PoolHost::lock)));
    delete state;
    view.set(&PoolHost::state, static_cast<Pool*>(nullptr));
    return kinoko_method_actor_pool_base_delete(manager, nullptr, flags);
}

extern "C" void kinoko_trace_i32(const char *,int32_t);
extern "C" KinokoActor *kinoko_actor_pool_request(KinokoActorPool *pool,uint32_t *handle) {
    static uint32_t count;
    if (count<3 || (count&63u)==0) kinoko_trace_i32("actor:request",static_cast<int32_t>(count));
    auto *actor=kinoko_actor_pool_acquire(pool,handle);
    if (actor) {
        ++count;
        if (count<=3 || (count&63u)==0) kinoko_trace_i32("actor:created",static_cast<int32_t>(count));
    }
    return actor;
}
