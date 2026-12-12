#include "kinoko/map_manager_records.hpp"
#include "kinoko/camera_records.hpp"
#include "kinoko/squirrel_binding_detail.hpp"
#include "kinoko/script_registration.h"
#include "kinoko/script_callbacks.h"
#include "kinoko/legacy_abi.h"
extern "C" {
void kinoko_trace_i32(const char*, int32_t);
void kinoko_trace_squirrel_table_entries(const char*, int32_t);
int32_t kinoko_camera_update_entry(struct SQVM*);
}
namespace {
using namespace kinoko::script;
using namespace kinoko::script::binding;
struct Field { const char* name; int32_t offset; bool integer; };
constexpr Field camera_fields[] = {
    {"x", offsetof(kinoko::camera::Record, x), false},
    {"y", offsetof(kinoko::camera::Record, y), false},
    {"cx", offsetof(kinoko::camera::Record, center_x), false},
    {"cy", offsetof(kinoko::camera::Record, center_y), false},
    {"offset_x", offsetof(kinoko::camera::Record, offset_x), false},
    {"offset_y", offsetof(kinoko::camera::Record, offset_y), false},
    {"left", offsetof(kinoko::camera::Record, bounds) + offsetof(kinoko::camera::Bounds, left), false},
    {"top", offsetof(kinoko::camera::Record, bounds) + offsetof(kinoko::camera::Bounds, top), false},
    {"right", offsetof(kinoko::camera::Record, bounds) + offsetof(kinoko::camera::Bounds, right), false},
    {"bottom", offsetof(kinoko::camera::Record, bounds) + offsetof(kinoko::camera::Bounds, bottom), false},
    {"width", offsetof(kinoko::camera::Record, width), false},
    {"height", offsetof(kinoko::camera::Record, height), false},
};
constexpr Field map_fields[] = {
    {"width", offsetof(kinoko::map::ManagerRecord, width), true},
    {"height", offsetof(kinoko::map::ManagerRecord, height), true},
    {"last_id", offsetof(kinoko::map::ManagerRecord, last_id), true},
    {"last_left", offsetof(kinoko::map::ManagerRecord, last_bounds) + offsetof(kinoko::camera::Bounds, left), false},
    {"last_top", offsetof(kinoko::map::ManagerRecord, last_bounds) + offsetof(kinoko::camera::Bounds, top), false},
    {"last_right", offsetof(kinoko::map::ManagerRecord, last_bounds) + offsetof(kinoko::camera::Bounds, right), false},
    {"last_bottom", offsetof(kinoko::map::ManagerRecord, last_bounds) + offsetof(kinoko::camera::Bounds, bottom), false},
};
// A 48-byte registration frame: VM/name, three SqPlus objects and the
// original unused word at +20. Each object retains its own external handle.
struct ClassState {
    SQVM *vm;
    const char *name;
    ObjectStorage klass;
    int32_t unused20;
    ObjectStorage first_table, second_table;
};
static_assert(sizeof(ClassState) == 48);
static_assert(offsetof(ClassState, klass) == 8);
static_assert(offsetof(ClassState, first_table) == 24);
static_assert(offsetof(ClassState, second_table) == 36);

int32_t create_class(ObjectStorage *output, SQVM *vm, const char *name,
                     const char *parent, int32_t *descriptor) {
    const auto top = sq_gettop(vm);
    kinoko_sqplus_object_initialize(output);
    if (kinoko_sqplus_create_class(vm, output, descriptor, name, parent)) {
        ObjectStorage temporary{};
        kinoko_sqplus_object_initialize(&temporary);
        ObjectView(output).push(current_vm());
        kinoko_sqplus_object_capture(&temporary, -1);
        sq_pop(current_vm(), 1);
        kinoko_sqplus_setup_hierarchy(reinterpret_cast<int32_t *>(&temporary)); // Consumes the by-value object.
    }
    sq_settop(vm, top);
    return address(output);
}
void construct(ClassState &state, const char *name, int32_t *descriptor) {
    state.vm = current_vm();
    state.name = name;
    state.unused20 = 0;
    kinoko_sqplus_object_initialize(&state.klass);
    kinoko_sqplus_object_new_table(&state.first_table);
    kinoko_sqplus_object_new_table(&state.second_table);
    ObjectStorage temporary{};
    create_class(&temporary, state.vm, state.name, nullptr, descriptor);
    kinoko_sqplus_object_assign(&state.klass, &temporary);
    kinoko_sqplus_object_destroy(&temporary);
}
template<size_t N> bool bind_fields(ObjectStorage* object, int32_t* descriptor, const Field (&fields)[N]) {
    for (const auto& field : fields) {
        auto bind = field.integer ? kinoko_sqplus_bind_integer : kinoko_sqplus_bind_float;
        if (!bind(object, descriptor, field.offset, field.name, 0)) return false;
    }
    return true;
}
struct CameraTarget { void *instance; void *method_slot; };
static_assert(sizeof(CameraTarget) == 8);
CameraTarget camera_receiver(SQVM *vm) {
    const auto top = sq_gettop(vm);
    SQUserPointer receiver = nullptr, payload = nullptr, tag = nullptr;
    CameraTarget result{
        SQ_SUCCEEDED(sq_getinstanceup(vm, 1, &receiver, nullptr)) ? receiver : nullptr,
        nullptr};
    const auto status = top >= 1 ? sq_getuserdata(vm, top, &payload, &tag) : 0;
    if (top >= 1 && SQ_SUCCEEDED(status) && !tag) result.method_slot = payload;
    // 466669..46668E uses the complete eight-byte SQObject.
    HSQOBJECT instance; sq_resetobject(&instance);
    if (top >= 1) sq_getstackobj(vm, 1, &instance);
    static int traces;
    if (traces < 16) {
        ++traces;
        kinoko_trace_i32("4665e0:vm", address(vm));
        kinoko_trace_i32("4665e0:result", address(&result));
        kinoko_trace_i32("4665e0:stack-count", top);
        kinoko_trace_i32("4665e0:instance-up", address(result.instance));
        kinoko_trace_i32("4665e0:userdata-status", status);
        kinoko_trace_i32("4665e0:userdata-payload", address(payload));
        kinoko_trace_i32("4665e0:userdata-tag", address(tag));
        kinoko_trace_i32("4665e0:instance-type", instance._type);
        kinoko_trace_i32("4665e0:instance-data", data_bits(instance));
    }
    ObjectStorage object{};
    kinoko_sqplus_object_construct_value(&object, instance._type, data_bits(instance));
    int32_t type = 0;
    kinoko_sqplus_object_typetag(&object, &type);
    if (type != address(kinoko_camera_binding_type())) {
        ObjectStorage inherited{};
        kinoko_sqplus_object_get_value(&object, &inherited, "__ot");
        result.instance = kinoko_sqplus_object_get_index_userpointer(
            &inherited, address(kinoko_camera_binding_type()));
        kinoko_sqplus_object_destroy(&inherited);
    }
    kinoko_sqplus_object_destroy(&object);
    return result;
}

} // namespace


namespace {
int32_t kinoko_call_camera_update(SQVM *vm) {
    static int32_t camera_native_trace_count;
    const auto target = camera_receiver(vm);
    if (!target.instance || !target.method_slot)
        return sq_throwerror(vm, "Invalid Instance Type");
    const auto method = load<void *>(target.method_slot);
    if (!method) return sq_throwerror(vm, "Invalid Instance Type");
    // 4668B3 passes the three words of a by-value SqPlus argument. The callee
    // consumes its reference; this caller does not destroy it again.
    int32_t arguments[3]{};
    kinoko_sqplus_argument_object(arguments, 0, vm);
    if (camera_native_trace_count < 16) {
        kinoko_trace_i32("466890:vm", address(vm));
        kinoko_trace_i32("466890:native-instance", address(target.instance));
        kinoko_trace_i32("466890:type-info", address(target.method_slot));
        kinoko_trace_i32("466890:method", address(method));
        kinoko_trace_i32("466890:arg0", arguments[0]);
        kinoko_trace_i32("466890:arg1", arguments[1]);
        kinoko_trace_i32("466890:arg2", arguments[2]);
        ++camera_native_trace_count;
    }
    kinoko_call_thiscall3_result(target.instance, method,
                                arguments[0], arguments[1], arguments[2]);
    return 0;
}
int32_t register_camera_binding_impl() {
    if (!current_vm()) return 0;
    const auto* source = kinoko_sqplus_root_object();
    if (!source) return 0;
    ObjectStorage root{};
    ClassState state{};
    kinoko_sqplus_object_copy_construct(&root, source);
    construct(state, "Camera", kinoko_camera_binding_type());
    auto *vm = state.vm;
    bool bound;
    {
        StackTop stack(vm);
        ObjectView(&state.klass).push(vm);
        const auto target = reinterpret_cast<void*>(kinoko_camera_set_update_callback);
        bound = bind_method(vm, "SetUpdateFunction", target, kinoko_camera_update_entry);
    }
    if (bound && bind_fields(&state.klass, kinoko_camera_binding_type(), camera_fields))
        kinoko_sqplus_object_assign(kinoko_camera_map_script_symbols()->camera_class, &state.klass);
    const auto value = ObjectView(&state.klass).value();
    if (data_bits(value)) {
        kinoko_trace_i32("camera-class:type", value._type);
        kinoko_trace_i32("camera-class:data", data_bits(value));
        kinoko_trace_squirrel_table_entries("camera-class-members", load<int32_t>(data_bits(value)+24));
    }
    kinoko_sqplus_object_destroy(&state.second_table);
    kinoko_sqplus_object_destroy(&state.first_table);
    kinoko_sqplus_object_destroy(&state.klass);
    kinoko_sqplus_object_destroy(&root);
    return 0;
}
int32_t register_map_binding_impl() {
    if (!current_vm()) return 0;
    ClassState state{};
    construct(state, "Map", kinoko_map_binding_type());
    bool bound = state.klass.value._type == OT_CLASS &&
        bind_fields(&state.klass, kinoko_map_binding_type(), map_fields);
    if (bound) {
        LocalHostObject layer;
        bound = kinoko_sqplus_object_raw_set_name(&state.klass, "layer_name", &layer.storage) != 0;
        if (bound) kinoko_sqplus_object_assign(kinoko_camera_map_script_symbols()->map_class, &state.klass);
    }
    kinoko_sqplus_object_destroy(&state.second_table);
    kinoko_sqplus_object_destroy(&state.first_table);
    const auto result = kinoko_sqplus_object_destroy(&state.klass);
    return bound ? address(result) : 0;
}
} // namespace
extern "C" int32_t kinoko_camera_update_entry(struct SQVM* vm) {
    return kinoko_call_camera_update(vm);
}
extern "C" int32_t kinoko_register_camera_binding(void) { return register_camera_binding_impl(); }
extern "C" int32_t kinoko_register_map_binding(void) { return register_map_binding_impl(); }
