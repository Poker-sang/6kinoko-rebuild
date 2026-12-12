#pragma once
#include "kinoko/map_layout_records.hpp"
#include <list>
#include <vector>

namespace kinoko::map {
struct Containers;

// Build the replacement before transferring the runtime. Its disposal
// callback must still see the destination's original layers and events.
class ContainerCopy {
public:
    explicit ContainerCopy(const Containers& source);
    void install(Containers& destination) noexcept;
private:
    std::list<RenderLayerRecord> layers;
    std::vector<KinokoActLayout*> events;
};
}
