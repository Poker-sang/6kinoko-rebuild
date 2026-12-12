#include "kinoko/squirrel_binding_detail.hpp"
#include "kinoko/script_registration.h"
#include "kinoko/sqrat_object_bridge.h"
#include "kinoko/squirrel_legacy_api.h"
#include "script_registration_host.hpp"
#include "kinoko/savedata.h"

namespace {
using namespace kinoko::script;
using namespace kinoko::script::binding;
inline SQVM*& primary_vm_slot = kinoko_act_vm;
inline auto show_call_stack_entry = kinoko_native_no_arguments_entry;
template<class Function> void* entry(Function function) {
    return reinterpret_cast<void*>(function);
}
// Original 473010 order; targets retain their existing recovered ABI adapters.
const NativeMethod methods[] = {
    {"PostQuitMessage", kinoko_host_close_window, kinoko_native_void_entry},
    {"ReadCSV", kinoko_script_read_csv, kinoko_native_string_object_result_entry},
    {"LoadTable", kinoko_savedata_load_file_entry, kinoko_native_string_object_result_entry},
    {"SaveTable", kinoko_savedata_save_file_entry, kinoko_native_string_object_result_entry},
    {"SetGlobalUpdateFunction", kinoko_script_set_global_update, kinoko_script_global_update_entry},
    {"SetInitFunctionByID", kinoko_script_set_init, kinoko_native_integer_pair_entry},
    {"LoadAnimationData", kinoko_script_load_animation, kinoko_native_string_bool_result_entry},
    {"CreateActor", kinoko_script_create_actor, kinoko_script_create_actor_entry},
    {"CreateActorFromMap", kinoko_script_create_map_actors, kinoko_native_string_object_callback},
    {"ClearActor", kinoko_script_clear_actors, kinoko_native_void_entry},
    {"MoveActor", kinoko_script_move_actors, kinoko_native_two_floats_entry},
    {"ClearCollision", kinoko_script_clear_collision, kinoko_native_void_entry},
    {"CreateCollision", kinoko_script_create_collision, kinoko_native_string_entry},
    {"CreateEvent", kinoko_script_create_event, kinoko_native_create_event_callback},
    {"ClearRenderLayer", kinoko_script_clear_render_layers, kinoko_native_void_entry},
    {"CreateRenderLayer", kinoko_script_create_render_layer, kinoko_native_string_entry},
    {"LoadAct", kinoko_script_load_act, kinoko_native_string_bool_result_entry},
    {"LoadMap", kinoko_script_load_map, kinoko_native_string_bool_result_entry},
    {"LoadSE", kinoko_audio_load_sound_table, kinoko_native_string_entry},
    {"ReleaseMap", kinoko_script_release_map, kinoko_native_void_entry},
    {"MessageBox", kinoko_host_show_message, kinoko_native_string_entry},
    {"dprint", kinoko_script_dprint_noop, kinoko_native_string_entry},
    {"Sleep", kinoko_host_sleep, kinoko_native_integer_entry},
    {"timeGetTime", kinoko_host_milliseconds, kinoko_native_integer_result_entry},
    {"PlaySE", kinoko_audio_play_sound, kinoko_native_integer_entry},
    {"PlayBgm", kinoko_audio_play_bgm, kinoko_native_string_two_integer_truth_callback},
    {"PlayBgmMargin", kinoko_audio_play_bgm_margin, kinoko_native_string_three_integer_truth_callback},
    {"FadeBgm", kinoko_audio_fade_bgm, kinoko_native_two_integer_entry},
    {"StopBgm", kinoko_audio_stop_bgm, kinoko_native_void_entry},
    {"PauseBgm", kinoko_audio_pause_bgm, kinoko_native_void_entry},
};
struct Constant { const char* name; int32_t value; };
constexpr Constant constants[] = {
    {"GP_CAMERA", 0x20000000}, {"GP_ACT", 0x40000000},
    {"GP_BACKGROUND", INT32_MIN}, {"PR_BACK", -1},
    {"PR_FRONT", 0xffff}, {"PR_WATER", 0x10000},
};
} // namespace

extern "C" void kinoko_register_global_methods(void* root_table) {
    if (!current_vm() || !root_table) return;
    // Store the address directly: MSVC's generic entry deduction can lose the
    // explicit throwing C-linkage function type under /EHsc.
    void* target = entry(reinterpret_cast<int32_t (__cdecl *)(void)>(
        &kinoko_script_show_call_stack));
    if (!kinoko_sqrat_bind_object_function(root_table, "ShowCallStack", &target, sizeof(target),
            entry(show_call_stack_entry), 0)) return;
    target = entry(&kinoko_script_compile_file_argument);
    if (!kinoko_sqrat_bind_object_function(root_table, "CompileFile", &target, sizeof(target),
            entry(kinoko_compile_file_native), 0)) return;
    for (const auto& method : methods) {
        auto* vm = current_vm();
        StackTop stack(vm);
        sq_pushroottable(vm);
        if (!bind_method(vm, method.name, method.target, method.wrapper)) return;
    }
}

namespace {
// The root Sqrat wrapper is five Win32 words: vtable, VM, HSQOBJECT and flag.
// Its HSQOBJECT is an external reference, not a SQObjectPtr placement object.
struct RootTableStorage {
    const void* vtable;
    SQVM *vm;
    HSQOBJECT value;
    int32_t owns_value;
};
static_assert(sizeof(RootTableStorage) == 20);
static_assert(offsetof(RootTableStorage, value) == 8);
static_assert(offsetof(RootTableStorage, owns_value) == 16);

void bind_root_mask(ObjectStorage &object, int32_t *storage, const char *name,
                    const char *result_label, const char *storage_label,
                    const char *type_label, const char *data_label,
                    const char *present_label) {
    kinoko_sqplus_object_copy_construct(&object, kinoko_sqplus_root_object());
    const auto result = kinoko_script_bind_root_value(reinterpret_cast<int32_t *>(&object),
        storage, const_cast<char *>(name), 0);
    const auto value = ObjectView(&object).value();
    kinoko_trace_i32(result_label, result);
    kinoko_trace_i32(storage_label, *storage);
    kinoko_trace_i32(type_label, value._type);
    kinoko_trace_i32(data_label, data_bits(value));
    kinoko_trace_i32(present_label, kinoko_sqplus_object_exists(&object, name));
    kinoko_sqplus_object_destroy(&object);
}

int32_t kinoko_register_root_bindings() {
    kinoko_trace("473010:enter");
    kinoko_script_initialize_root();
    primary_vm_slot = current_vm();
    auto* vm_address = primary_vm_slot;
    RootTableStorage root{};
    root.vtable = kinoko_sqrat_object_vtable();
    root.vm = current_vm();
    root.owns_value = 1;
    sq_resetobject(&root.value);
    root.vtable = kinoko_sqrat_root_vtable();
    sq_pushroottable(current_vm());
    sq_getstackobj(current_vm(), -1, &root.value);
    sq_addref(root.vm, &root.value);
    sq_pop(current_vm(), 1);
    kinoko_register_global_methods(&root);

    ObjectStorage object{};
    bind_root_mask(object, &kinoko_game_masks.update, "updateMask",
        "473010:update-bind-result", "473010:update-storage",
        "473010:update-object-type", "473010:update-object-data",
        "473010:update-present");
    bind_root_mask(object, &kinoko_game_masks.render, "renderMask",
        "473010:render-bind-result", "473010:render-storage",
        "473010:render-object-type", "473010:render-object-data",
        "473010:render-present");
    for (const auto &constant : constants) {
        kinoko_sqplus_object_copy_construct(&object, kinoko_sqplus_root_object());
        kinoko_script_bind_root_integer(reinterpret_cast<int32_t *>(&object),
                        constant.value, const_cast<char *>(constant.name));
        kinoko_sqplus_object_destroy(&object);
    }
    kinoko_actor_register_script_class();
    kinoko_register_input_class();
    kinoko_register_camera_binding();
    kinoko_register_map_binding();
    kinoko_script_load_file(const_cast<char *>("data/script/class_def.nut"),
                            kinoko_script_root());
    return sq_release(root.vm, &root.value);
}
} // namespace
extern "C" int32_t kinoko_register_root_bindings_entry(void) { return kinoko_register_root_bindings(); }
