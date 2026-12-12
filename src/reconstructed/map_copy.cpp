#include "kinoko/squirrel_host_compat.h"
#include "kinoko/map_manager_records.hpp"
#include "map_container_copy.hpp"
#include "kinoko/act_resource.h"
#include <cstdlib>
#include <new>
#include <optional>

using namespace kinoko::map;
extern "C" KinokoMapManager* kinoko_map_manager_assign(KinokoMapManager *destination, KinokoMapManager *source) {
    if (!destination || !source) return nullptr;
    const ManagerView out(destination), in(source);
    if (destination == source) {
        kinoko_sqplus_object_assign(destination, source);
        return destination;
    }
    const auto* original = in.get(&ManagerRecord::containers);
    if (!original || !out.get(&ManagerRecord::containers)) return nullptr;
    std::optional<ContainerCopy> copy;
    try {
        copy.emplace(*original);
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
    kinoko_sqplus_object_assign(destination, source);
    out.set(&ManagerRecord::source_act, in.get(&ManagerRecord::source_act));
    out.set(&ManagerRecord::source_holder, in.get(&ManagerRecord::source_holder));
    // 470100 copies the two raw owners but transfers auto_ptr's runtime.
    auto *player = in.get(&ManagerRecord::player);
    in.set(&ManagerRecord::player, static_cast<KinokoActRuntime *>(nullptr));
    auto *previous = out.get(&ManagerRecord::player);
    if (player != previous && previous) {
        kinoko_act_runtime_dispose(previous);
        std::free(previous);
    }
    out.set(&ManagerRecord::player, player);
    auto* target = out.get(&ManagerRecord::containers);
    if (!target) return nullptr;
    copy->install(*target);
    out.set(&ManagerRecord::unknown52, in.get(&ManagerRecord::unknown52));
    out.set(&ManagerRecord::last_id, in.get(&ManagerRecord::last_id));
    out.set(&ManagerRecord::last_bounds, in.get(&ManagerRecord::last_bounds));
    out.set(&ManagerRecord::width, in.get(&ManagerRecord::width));
    out.set(&ManagerRecord::height, in.get(&ManagerRecord::height));
    return destination;
}
