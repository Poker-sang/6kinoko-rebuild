#include "kinoko/squirrel_binding_detail.hpp"
#include "kinoko/script_registration.h"
#include "script_registration_host.hpp"
#include "kinoko/game_host.h"
#include "kinoko/input_devices.h"
#include "kinoko/direct_input.h"

namespace {
using namespace kinoko::script;
using namespace kinoko::script::binding;
// Native input callbacks borrow the actual manager pointer.
KinokoInputManager* input_receiver(void* self) { return static_cast<KinokoInputManager*>(self); }
int32_t save_config(void* self, const char* path) { return kinoko_input_save_config(input_receiver(self), path); }
int32_t load_config(void* self, const char* path) { return kinoko_input_load_config(input_receiver(self), path); }
int32_t set_assignment(void* self, int32_t device, int32_t field, int32_t value) {
    return kinoko_input_set_assignment(input_receiver(self), device, field, value);
}
int32_t wait_assignment(void* self, int32_t device, int32_t field) {
    return kinoko_input_wait_assignment(input_receiver(self), device, field);
}
int32_t get_assignment(void* self, int32_t device, int32_t field) {
    return kinoko_input_get_assignment(input_receiver(self), device, field);
}
const NativeMethod methods[] = {
    {"Save", save_config, kinoko_input_save_entry},
    {"Load", load_config, kinoko_input_save_entry},
    {"SetAssign", set_assignment, kinoko_input_assign_entry},
    {"WaitAssign", wait_assignment, kinoko_input_wait_entry},
    {"GetAssign", get_assignment, kinoko_input_get_entry},
};
struct Field { const char* name; int32_t offset; bool boolean; };
// Original 46D950 order: s0 follows s9; button/key names intentionally alias.
constexpr Field fields[] = {
    {"x", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, x)), false},
    {"y", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, y)), false},
    {"br0", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, released[0])), true},
    {"br1", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, released[1])), true},
    {"br2", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, released[2])), true},
    {"br3", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, released[3])), true},
    {"b0", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, buttons[0])), false},
    {"b1", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, buttons[1])), false},
    {"b2", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, buttons[2])), false},
    {"b3", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, buttons[3])), false},
    {"b4", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, buttons[4])), false},
    {"kr0", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, released[0])), true},
    {"kr1", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, released[1])), true},
    {"kr2", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, released[2])), true},
    {"kr3", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, released[3])), true},
    {"k0", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, buttons[0])), false},
    {"k1", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, buttons[1])), false},
    {"k2", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, buttons[2])), false},
    {"k3", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, buttons[3])), false},
    {"k4", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, buttons[4])), false},
    {"k5", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, buttons[5])), false},
    {"s1", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, digits[1])), false},
    {"s2", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, digits[2])), false},
    {"s3", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, digits[3])), false},
    {"s4", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, digits[4])), false},
    {"s5", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, digits[5])), false},
    {"s6", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, digits[6])), false},
    {"s7", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, digits[7])), false},
    {"s8", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, digits[8])), false},
    {"s9", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, digits[9])), false},
    {"s0", static_cast<int32_t>(offsetof(KinokoInputManager, published) + offsetof(KinokoInputPublishedState, digits[0])), false},
};

// Original 46CFB0 class builder: 48-byte SqPlus class binding storage.
void construct_input_class(ClassBindingStorage& state) {
    state.vm = current_vm();
    state.name = "Input";
    kinoko_sqplus_object_initialize(&state.klass);
    state.parent = nullptr;
    kinoko_sqplus_object_new_table(&state.members);
    kinoko_sqplus_object_new_table(&state.methods);
    auto* vm = current_vm();
    const auto top = sq_gettop(vm);
    ObjectStorage temporary{}, nested{};
    kinoko_sqplus_object_initialize(&temporary);
    if (kinoko_sqplus_create_class(state.vm, &temporary, kinoko_input_binding_type(), state.name, nullptr)) {
        kinoko_sqplus_object_initialize(&nested);
        ObjectView(&temporary).push(vm);
        kinoko_sqplus_object_capture(&nested, -1);
        sq_pop(vm, 1);
        kinoko_sqplus_setup_hierarchy(&nested);
    }
    sq_settop(vm, top);
    kinoko_sqplus_object_assign(&state.klass, &temporary);
    kinoko_sqplus_object_destroy(&temporary);
}
bool bind_input_members(ClassBindingStorage& state) {
    auto* vm = state.vm;
    for (const auto& method : methods) {
        StackTop stack(vm);
        ObjectView(&state.klass).push(vm);
        if (!bind_method(vm, method.name, method.target, method.wrapper)) return false;
    }
    auto* descriptor = kinoko_input_binding_type();
    for (const auto& field : fields) {
        auto bind = field.boolean ? kinoko_sqplus_bind_boolean : kinoko_sqplus_bind_integer;
        if (!bind(&state.klass, descriptor, field.offset, field.name, 0)) return false;
    }
    return true;
}
} // namespace

extern "C" int32_t kinoko_register_input_class(void) {
    if (!current_vm()) return 0;
    const auto* source = kinoko_sqplus_root_object();
    if (!source) return 0;
    ObjectStorage root{};
    ClassBindingStorage state{};
    kinoko_sqplus_object_copy_construct(&root, source);
    construct_input_class(state);
    const bool bound = bind_input_members(state);
    if (bound) {
        LocalHostObject temporary;
        kinoko_sqplus_object_assign(kinoko_input_script_symbols()->input_class,
            kinoko_sqplus_object_get_value(&root, &temporary.storage, "Input"));
    }
    kinoko_sqplus_object_destroy(&state.methods);
    kinoko_sqplus_object_destroy(&state.members);
    kinoko_sqplus_object_destroy(&state.klass);
    const auto result = kinoko_sqplus_object_destroy(&root);
    return bound ? address(result) : 0;
}

// Original 46E6F0 receives the 0x513CC0 CInputManager in ECX. The host
// retains the 0x600-byte allocation; these symbols borrow its SqPlus globals.
extern "C" int32_t kinoko_input_initialize_script_instance(KinokoInputManager* manager) {
    if (!manager || !current_vm()) return 0;
    const auto& host = *kinoko_input_script_symbols();
    if (kinoko_sqplus_object_type(host.input_class) != OT_CLASS ||
        kinoko_sqplus_object_type(host.root) != OT_TABLE) return 0;

    const bool fresh = !manager->devices;
    if (fresh) {
        if (manager->cluster.devices || manager->keys.keys) return 0;
        const auto bytes = manager == kinoko_game_objects()->input ? host.manager_storage_bytes : sizeof(*manager);
        std::memset(manager, 0, bytes);
        kinoko_sqplus_object_initialize(manager->script_object);
        kinoko_input_manager_construct_devices(manager, static_cast<uint32_t>(kinoko_input_snapshot.controller_count));
    }
    if (!manager->devices || !manager->cluster.devices || !manager->keys.keys) return 0;
    kinoko_trace("46e6f0:begin");
    kinoko_trace_i32("46e6f0:this", static_cast<int32_t>(reinterpret_cast<uintptr_t>(manager)));
    kinoko_trace_i32("46e6f0:g644", static_cast<int32_t>(reinterpret_cast<uintptr_t>(host.vm)));
    const auto* input_class = static_cast<const int32_t*>(host.input_class);
    kinoko_trace_i32("46e6f0:g629-type", input_class[0]);
    kinoko_trace_i32("46e6f0:g629-data", input_class[1]);
    LocalHostObject instance;
    kinoko_sqplus_object_new_instance(&instance.storage, host.input_class);
    kinoko_trace_i32("46e6f0:instance-type", instance.storage.value._type);
    kinoko_trace_i32("46e6f0:instance-data", data_bits(instance.storage.value));
    if (instance.storage.value._type != OT_INSTANCE ||
        !kinoko_sqplus_object_set_instance(&instance.storage, manager) ||
        !kinoko_sqplus_object_raw_set_name(host.root, "input", &instance.storage)) {
        if (fresh) kinoko_input_manager_destroy_devices(manager);
        return 0;
    }
    if (!fresh) kinoko_sqplus_object_set_instance(manager->script_object, nullptr);
    kinoko_sqplus_object_assign(manager->script_object, &instance.storage);
    kinoko_trace("46e6f0:done");
    return 1;
}
