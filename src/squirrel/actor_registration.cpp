#include "kinoko/actor_records.hpp"
#include "kinoko/squirrel_binding_detail.hpp"
#include "kinoko/actor_methods.h"
#include "kinoko/actor_animation.h"
#include "kinoko/actor_lifecycle.h"
#include "kinoko/legacy_method_entries.h"
#include "kinoko/script_callbacks.h"
#include "kinoko/actor_manager.h"

namespace {
using namespace kinoko::script;
using namespace kinoko::script::binding;
enum class FieldKind { Integer, Float, Boolean };
struct ActorField { const char* name; int32_t offset; FieldKind kind; int32_t flags; };
// Original 460E00 registration order and storage offsets. In particular,
// isActive/isStatic share one byte; InterrputCollisionCallback is not a typo here.
const NativeMethod methods[] = {
    {"Release", kinoko_actor_release, kinoko_sqplus_void_method},
    {"Reset", kinoko_actor_reset_method, kinoko_sqplus_void_method},
    {"SetUpdateFunction", kinoko_actor_set_update_callback, kinoko_sqplus_object_method},
    {"SetCollisionCallbackFunction", kinoko_actor_set_collision_callback, kinoko_sqplus_object_method},
    {"InterrputCollisionCallback", kinoko_actor_interrupt_collision, kinoko_sqplus_void_method},
    {"SetTake", kinoko_actor_set_take_method, kinoko_sqplus_integer_method},
    {"SetStep", kinoko_actor_set_step_method, kinoko_sqplus_object_method},
    {"SetChipFlag", kinoko_actor_set_chip_flags, kinoko_sqplus_integer_method},
    {"SetChipBoundType", kinoko_actor_set_chip_bound_type, kinoko_sqplus_integer_method},
    {"GetChipID", kinoko_actor_get_chip_id, kinoko_sqplus_integer_method},
    {"GetChipFlag", kinoko_actor_get_chip_flags, kinoko_sqplus_integer_result_method},
    {"IsExistChip", kinoko_actor_has_chip, kinoko_sqplus_rectangle_method},
    {"ResetPriority", kinoko_actor_reset_priority_method, kinoko_sqplus_integer_method},
    {"SyncAnimation", kinoko_actor_sync_animation, kinoko_sqplus_object_method},
    {"Move", kinoko_method_actor_move, kinoko_sqplus_move_method},
};
constexpr ActorField fields[] = {
    {"timeTotal", offsetof(kinoko::actor::ActorRecord, take_duration), FieldKind::Integer, 0},
    {"px", offsetof(kinoko::actor::ActorRecord, offset_x), FieldKind::Float, 0},
    {"py", offsetof(kinoko::actor::ActorRecord, offset_y), FieldKind::Float, 0},
    {"sx", offsetof(kinoko::actor::ActorRecord, scale_x), FieldKind::Float, 0},
    {"sy", offsetof(kinoko::actor::ActorRecord, scale_y), FieldKind::Float, 0},
    {"rotate", offsetof(kinoko::actor::ActorRecord, rotation), FieldKind::Float, 0},
    {"scale", offsetof(kinoko::actor::ActorRecord, scale), FieldKind::Float, 0},
    {"a", offsetof(kinoko::actor::ActorRecord, alpha), FieldKind::Integer, 0},
    {"r", offsetof(kinoko::actor::ActorRecord, red), FieldKind::Integer, 0},
    {"g", offsetof(kinoko::actor::ActorRecord, green), FieldKind::Integer, 0},
    {"b", offsetof(kinoko::actor::ActorRecord, blue), FieldKind::Integer, 0},
    {"blend", offsetof(kinoko::actor::ActorRecord, blend), FieldKind::Integer, 0},
    {"take", offsetof(kinoko::actor::ActorRecord, take), FieldKind::Integer, 1},
    {"id", offsetof(kinoko::actor::ActorRecord, id), FieldKind::Integer, 0},
    {"priority", offsetof(kinoko::actor::ActorRecord, priority), FieldKind::Integer, 0},
    {"updateGroup", offsetof(kinoko::actor::ActorRecord, update_group), FieldKind::Integer, 0},
    {"flag", offsetof(kinoko::actor::ActorRecord, flags), FieldKind::Integer, 0},
    {"isActive", offsetof(kinoko::actor::ActorRecord, active), FieldKind::Boolean, 0},
    {"isStatic", offsetof(kinoko::actor::ActorRecord, active), FieldKind::Boolean, 0},
    {"isVisible", offsetof(kinoko::actor::ActorRecord, visible), FieldKind::Boolean, 0},
    {"ox", offsetof(kinoko::actor::ActorRecord, spawn_x), FieldKind::Float, 0},
    {"oy", offsetof(kinoko::actor::ActorRecord, spawn_y), FieldKind::Float, 0},
    {"x", offsetof(kinoko::actor::ActorRecord, x), FieldKind::Float, 0},
    {"y", offsetof(kinoko::actor::ActorRecord, y), FieldKind::Float, 0},
    {"freeWidth", offsetof(kinoko::actor::ActorRecord, free_width), FieldKind::Float, 0},
    {"freeHeight", offsetof(kinoko::actor::ActorRecord, free_height), FieldKind::Float, 0},
    {"direction", offsetof(kinoko::actor::ActorRecord, direction), FieldKind::Float, 0},
    {"pitch", offsetof(kinoko::actor::ActorRecord, pitch), FieldKind::Float, 0},
    {"pitchTop", offsetof(kinoko::actor::ActorRecord, pitch_top), FieldKind::Float, 0},
    {"vx", offsetof(kinoko::actor::ActorRecord, velocity_x), FieldKind::Float, 0},
    {"vy", offsetof(kinoko::actor::ActorRecord, velocity_y), FieldKind::Float, 0},
    {"collisionFlag", offsetof(kinoko::actor::ActorRecord, collision_flags), FieldKind::Integer, 0},
    {"hitLeft", offsetof(kinoko::actor::ActorRecord, hits) + 0 * sizeof(int32_t), FieldKind::Integer, 0},
    {"hitRight", offsetof(kinoko::actor::ActorRecord, hits) + 2 * sizeof(int32_t), FieldKind::Integer, 0},
    {"hitTop", offsetof(kinoko::actor::ActorRecord, hits) + 1 * sizeof(int32_t), FieldKind::Integer, 0},
    {"hitBottom", offsetof(kinoko::actor::ActorRecord, hits) + 3 * sizeof(int32_t), FieldKind::Integer, 0},
    {"left", offsetof(kinoko::actor::ActorRecord, world_bounds) + offsetof(kinoko::actor::Bounds, left), FieldKind::Float, 0},
    {"top", offsetof(kinoko::actor::ActorRecord, world_bounds) + offsetof(kinoko::actor::Bounds, top), FieldKind::Float, 0},
    {"right", offsetof(kinoko::actor::ActorRecord, world_bounds) + offsetof(kinoko::actor::Bounds, right), FieldKind::Float, 0},
    {"bottom", offsetof(kinoko::actor::ActorRecord, world_bounds) + offsetof(kinoko::actor::Bounds, bottom), FieldKind::Float, 0},
    {"xPrev", offsetof(kinoko::actor::ActorRecord, previous_x), FieldKind::Float, 0},
    {"yPrev", offsetof(kinoko::actor::ActorRecord, previous_y), FieldKind::Float, 0},
    {"leftPrev", offsetof(kinoko::actor::ActorRecord, previous_bounds) + offsetof(kinoko::actor::Bounds, left), FieldKind::Float, 0},
    {"topPrev", offsetof(kinoko::actor::ActorRecord, previous_bounds) + offsetof(kinoko::actor::Bounds, top), FieldKind::Float, 0},
    {"rightPrev", offsetof(kinoko::actor::ActorRecord, previous_bounds) + offsetof(kinoko::actor::Bounds, right), FieldKind::Float, 0},
    {"bottomPrev", offsetof(kinoko::actor::ActorRecord, previous_bounds) + offsetof(kinoko::actor::Bounds, bottom), FieldKind::Float, 0},
    {"collisionGroup", offsetof(kinoko::actor::ActorRecord, collision_group), FieldKind::Integer, 0},
    {"collisionMask", offsetof(kinoko::actor::ActorRecord, collision_mask), FieldKind::Integer, 0},
    {"callbackGroup", offsetof(kinoko::actor::ActorRecord, callback_group), FieldKind::Integer, 0},
    {"callbackMask", offsetof(kinoko::actor::ActorRecord, callback_mask), FieldKind::Integer, 0},
};
} // namespace

extern "C" int32_t kinoko_actor_register_script_class(void) {
    auto* vm = kinoko_actor_default_vm();
    if (!vm) return 0;
    LocalHostObject actor;
    kinoko_sqplus_define_actor_class(&actor.storage, "Actor", nullptr);
    if (actor.storage.value._type != OT_CLASS) return 0;
    for (const auto& method : methods) {
        if (!kinoko_sqplus_register_actor_method(vm, &actor.storage, method.name,
                                                method.target, method.wrapper, 0))
            return 0;
    }
    auto* descriptor = kinoko_native_binding_type(-1);
    for (const auto& field : fields) {
        auto bind = field.kind == FieldKind::Integer ? kinoko_sqplus_bind_integer :
            field.kind == FieldKind::Float ? kinoko_sqplus_bind_float : kinoko_sqplus_bind_boolean;
        if (!bind(&actor.storage, descriptor, field.offset, field.name, field.flags)) return 0;
    }
    LocalHostObject empty;
    const auto make_key = [](void* destination, const char* name) {
        LocalHostObject key;
        kinoko_sqplus_object_assign(destination, kinoko_sqplus_new_string(&key.storage, name));
    };
    make_key(kinoko_actor_step_key(), "step");
    make_key(kinoko_actor_user_key(), "user");
    if (!kinoko_sqplus_object_raw_set_object(&actor.storage, kinoko_actor_step_key(), &empty.storage) ||
        !kinoko_sqplus_object_raw_set_object(&actor.storage, kinoko_actor_user_key(), &empty.storage))
        return 0;
    kinoko_sqplus_object_assign(kinoko_actor_class_object(), &actor.storage);
    // Preserve the legacy destructor result at the integer ABI boundary.
    return ObjectView(&actor.storage).payload_address();
}
