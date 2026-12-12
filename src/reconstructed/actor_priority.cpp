#include "kinoko/actor_priority.h"
#include "kinoko/actor_records.hpp"
#include "kinoko/legacy_memory.hpp"
#include <iterator>
#include <map>
#include <memory>
#include <new>
#include <utility>

namespace {
struct Entry;
using Tree = std::multimap<int32_t, std::unique_ptr<Entry>>;
struct Entry { KinokoActor *actor; Tree::iterator position; };
struct Index { void *policy; Tree *storage; int32_t count; };
static_assert(sizeof(Index) == sizeof(kinoko::actor::TreeIndex));
using IndexView = kinoko::native::RecordView<Index>;
Tree *storage(void *index) { return IndexView(index).get(&Index::storage); }
void publish_count(void* index, const Tree& items) {
    IndexView(index).set(&Index::count, static_cast<int32_t>(items.size()));
}
void* token(Tree& items, Tree::iterator position) {
    return position == items.end() ? static_cast<void*>(&items) : position->second.get();
}
Tree* create_tree(void* index) {
    auto* items = kinoko::legacy::try_new<Tree>();
    const IndexView view(index);
    view.set(&Index::storage, items);
    view.set(&Index::count, int32_t{0});
    return items;
}
}

extern "C" void kinoko_priority_construct(void* index) { create_tree(index); }

extern "C" void kinoko_priority_clear(void* index) {
    if (auto* items = storage(index)) {
        items->clear();
        publish_count(index, *items);
    }
}

extern "C" void kinoko_priority_destroy(void* index) {
    delete storage(index);
    const IndexView view(index);
    view.set(&Index::storage, static_cast<Tree*>(nullptr));
    view.set(&Index::count, int32_t{0});
}

extern "C" void* kinoko_actor_priority_insert_ordered(void* index, KinokoActor* actor, int32_t insert_left) {
    try {
        auto* items = storage(index);
        if (!items) items = create_tree(index);
        if (!items) return nullptr;
        auto entry = std::make_unique<Entry>();
        entry->actor = actor;
        const auto key = actor ? kinoko::actor::ActorView(actor).get(&kinoko::actor::ActorRecord::priority) : 0;
        const auto hint = insert_left ? items->lower_bound(key) : items->upper_bound(key);
        const auto position = items->emplace_hint(hint, key, std::move(entry));
        position->second->position = position;
        publish_count(index, *items);
        return position->second.get();
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
}

void kinoko::actor::reposition_priority(void* index, void* entry_token, int32_t priority) {
    auto& items = *storage(index);
    auto* entry = static_cast<Entry*>(entry_token);
    auto node = items.extract(entry->position);
    node.key() = priority;
    entry->position = items.insert(items.upper_bound(priority), std::move(node));
}
extern "C" void *kinoko_actor_priority_insert(void *index,KinokoActor *actor) {
    return kinoko_actor_priority_insert_ordered(index,actor,0);
}
extern "C" void* kinoko_actor_priority_erase_next(void* index, void* entry) {
    auto* items = storage(index);
    if (!items || !entry || entry == items) return nullptr;
    const auto next = items->erase(static_cast<Entry*>(entry)->position);
    publish_count(index, *items);
    return token(*items, next);
}
extern "C" void kinoko_actor_priority_erase(void* index, void* entry) {
    kinoko_actor_priority_erase_next(index, entry);
}
extern "C" void* kinoko_actor_priority_first(void* index) {
    auto* items = storage(index);
    return items ? token(*items, items->begin()) : nullptr;
}
extern "C" void* kinoko_actor_priority_next(void* index, void* entry) {
    return token(*storage(index), std::next(static_cast<Entry*>(entry)->position));
}
extern "C" KinokoActor* kinoko_actor_priority_value(void* entry) {
    return static_cast<Entry*>(entry)->actor;
}
