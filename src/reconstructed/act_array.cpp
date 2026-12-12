#include "kinoko/act_array.hpp"
#include "kinoko/legacy_memory.hpp"
#include "kinoko/native_record_view.hpp"
#include <cstdint>
#include <cstring>
#include <stdexcept>

namespace {
using kinoko::ActArray;
constexpr uint32_t max_entries = 0x10000;
struct ArrayRecord { void **begin, **end; ActArray* owner; };
using View = kinoko::native::RecordView<ArrayRecord>;
static_assert(sizeof(ArrayRecord) == 12);

void publish(void* slot, ActArray* values) noexcept {
    auto* begin = values && !values->empty() ? values->data() : nullptr;
    const View view(slot);
    view.set(&ArrayRecord::begin, begin);
    view.set(&ArrayRecord::end, begin ? begin + values->size() : nullptr);
    view.set(&ArrayRecord::owner, values);
}
}

void kinoko::replace_act_array(void* slot, std::unique_ptr<ActArray> values) noexcept {
    delete View(slot).get(&ArrayRecord::owner);
    publish(slot, values.release());
}

extern "C" int32_t kinoko_act_array_prepare(void* slot, uint32_t count) {
    if (count > max_entries) return 0;
    try {
        auto values = std::make_unique<ActArray>(count);
        kinoko::replace_act_array(slot, std::move(values));
        const View view(slot);
        view.set(&ArrayRecord::end, view.get(&ArrayRecord::begin));
        return 1;
    } catch (...) {
        return 0;
    }
}

extern "C" void kinoko_act_array_clone(void* destination, const void* source) noexcept(false) {
    const auto record = kinoko::legacy::load<ArrayRecord>(source);
    const auto begin = reinterpret_cast<uintptr_t>(record.begin);
    const auto end = reinterpret_cast<uintptr_t>(record.end);
    if (end < begin || (!begin && end)) throw std::length_error("ACT array");
    const auto bytes = end - begin;
    if (bytes % sizeof(void*) || bytes / sizeof(void*) > max_entries)
        throw std::length_error("ACT array");

    // A borrowed span may point at typed layer slots, not a void* array.
    auto values = std::make_unique<ActArray>(bytes / sizeof(void*));
    if (bytes) std::memcpy(values->data(), record.begin, bytes);
    kinoko::replace_act_array(destination, std::move(values));
}

extern "C" void kinoko_act_array_append(void* slot, void* value) noexcept(false) {
    auto* values = View(slot).get(&ArrayRecord::owner);
    if (!values) {
        kinoko::replace_act_array(slot, std::make_unique<ActArray>(1, value));
        return;
    }
    if (values->size() >= max_entries) throw std::length_error("ACT array");
    values->push_back(value);
    publish(slot, values);
}

extern "C" void kinoko_act_array_destroy(void* slot) {
    kinoko::replace_act_array(slot, nullptr);
}
