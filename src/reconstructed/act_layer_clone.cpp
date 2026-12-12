#include "kinoko/act_array.h"
#include "kinoko/act_key_records.hpp"
#include "kinoko/act_runtime.h"
#include "kinoko/act_script_text.hpp"
#include "kinoko/act_layer_storage.hpp"
#include "kinoko/legacy_memory.hpp"
#include "kinoko/legacy_method_entries.h"
#include "kinoko/legacy_string.hpp"
#include "kinoko/upstream_bindings.hpp"
#include <memory>
#include <unordered_set>

extern "C" struct SQVM* kinoko_act_vm;

namespace {
using kinoko::legacy::load;
namespace sqrat = kinoko::script::upstream;

void assign_object(kinoko::act::LayerObjectView destination, kinoko::act::LayerObjectView source) {
    using kinoko::act::LayerObjectRecord;
    const auto old_vm = destination.get(&LayerObjectRecord::vm);
    const auto old_value = load<HSQOBJECT>(destination.bytes(&LayerObjectRecord::value));
    if (old_vm) sqrat::sqrat_destroy_object(old_vm, old_value,
        destination.get(&LayerObjectRecord::owns_reference) != 0);
    // 41ECA0 copies exactly VM, pair and ownership (13 bytes); neither
    // destination vtable nor trailing padding participates in the copy.
    auto* vm = source.get(&LayerObjectRecord::vm);
    const auto owns = source.get(&LayerObjectRecord::owns_reference);
    destination.set(&LayerObjectRecord::owns_reference, uint8_t{0});
    destination.set(&LayerObjectRecord::vm, vm);
    destination.set(&LayerObjectRecord::value, source.get(&LayerObjectRecord::value));
    if (vm && owns)
        sqrat::sqrat_retain(vm, load<HSQOBJECT>(destination.bytes(&LayerObjectRecord::value)));
    destination.set(&LayerObjectRecord::owns_reference, owns);
}

void clone_list(KinokoActLayer* layer, kinoko::act::LayerStorageView source,
                kinoko::act::LayerListRecord kinoko::act::LayerStorageRecord::*member) {
    using namespace kinoko::act;
    const auto target = LayerStorageView(layer).view(member);
    auto* head = source.view(member).get(&LayerListRecord::head);
    if (!head) return;
    std::unordered_set<KeyNode*> visited;
    for (auto* node = load<KeyNode>(head).next; node != head; node = load<KeyNode>(node).next) {
        if (!node || visited.size() >= 0x10000 || !visited.insert(node).second) throw std::bad_alloc();
        auto* original = load<KeyNode>(node).key;
        if (!original) throw std::bad_alloc();
        using Clone = void* (__thiscall*)(void*);
        const auto* methods = load<const unsigned char*>(original);
        auto* copy = load<Clone>(methods + 5 * sizeof(void*))(original);
        std::unique_ptr<void, decltype(&kinoko_destroy_cact_key)> owner(copy, kinoko_destroy_cact_key);
        if (!copy || !kinoko_act_append_list(target.bytes(&LayerListRecord::head), copy)) throw std::bad_alloc();
        owner.release();
        target.set(&LayerListRecord::count, target.get(&LayerListRecord::count) + 1);
        // Timelines share the list representation, but have no layout pointer.
        if (member == &LayerStorageRecord::keys) {
            auto* layout = KeyView(copy).get(&KeyRecord::layout);
            if (layout) {
                using Bind = int32_t (__thiscall*)(KinokoActLayout*, KinokoActLayer*);
                const auto* layout_methods = load<const unsigned char*>(layout);
                load<Bind>(layout_methods + 6 * sizeof(void*))(layout, layer);
            }
        }
    }
}
}

// Original 41EA50 and its 41ECA0 assignment: constructor-owned containers,
// shallow hierarchy links, deep keys, and source-backed Sqrat reference copies.
extern "C" KinokoActLayer* __fastcall kinoko_method_clone_act_layer(KinokoActLayer* source, void*) {
    if (!source) return nullptr;
    try {
        using namespace kinoko::act;
        auto owned = make_layer(kinoko_act_vm);
        if (!owned) return nullptr;
        const LayerStorageView destination(owned.get()), original(source);
        const auto target_links = destination.view(&LayerStorageRecord::association);
        const auto source_links = original.view(&LayerStorageRecord::association);
        target_links.set(&LayerAssociationRecord::property_aliases, source_links.get(&LayerAssociationRecord::property_aliases));
        kinoko_act_array_clone(target_links.bytes(&LayerAssociationRecord::children),
                               source_links.bytes(&LayerAssociationRecord::children));
        target_links.set(&LayerAssociationRecord::parent, source_links.get(&LayerAssociationRecord::parent));
        *target_links.bytes(&LayerAssociationRecord::flags92) =
            *source_links.bytes(&LayerAssociationRecord::flags92);
        target_links.set(&LayerAssociationRecord::resource_id, source_links.get(&LayerAssociationRecord::resource_id));
        target_links.set(&LayerAssociationRecord::resource, source_links.get(&LayerAssociationRecord::resource));
        target_links.set(&LayerAssociationRecord::layer_id, source_links.get(&LayerAssociationRecord::layer_id));
        target_links.set(&LayerAssociationRecord::parent_id, source_links.get(&LayerAssociationRecord::parent_id));
        const kinoko::legacy::StringView input(original.bytes(&LayerStorageRecord::name)),
                                         output(destination.bytes(&LayerStorageRecord::name));
        output.assign(input.data(), input.length());
        if (output.length() != input.length()) return nullptr;
        destination.set(&LayerStorageRecord::visibility_flags, original.get(&LayerStorageRecord::visibility_flags));
        destination.set(&LayerStorageRecord::position, original.get(&LayerStorageRecord::position));
        destination.set(&LayerStorageRecord::origin_bits, original.get(&LayerStorageRecord::origin_bits));
        destination.set(&LayerStorageRecord::previous_position, original.get(&LayerStorageRecord::previous_position));
        const ScriptTextView target_script(destination.bytes(&LayerStorageRecord::script));
        const ScriptTextView source_script(original.bytes(&LayerStorageRecord::script));
        assign_script_payload(target_script, source_script);
        assign_object(destination.view(&LayerStorageRecord::script_object), original.view(&LayerStorageRecord::script_object));
        assign_object(destination.view(&LayerStorageRecord::layout_object), original.view(&LayerStorageRecord::layout_object));
        copy_script_text(target_script, source_script);
        clone_list(owned.get(), original, &LayerStorageRecord::keys);
        clone_list(owned.get(), original, &LayerStorageRecord::timelines);
        return owned.release();
    } catch (...) {
        return nullptr;
    }
}
