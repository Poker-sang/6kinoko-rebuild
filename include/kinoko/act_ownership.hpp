#pragma once
#include "kinoko/act_types.h"
#include "kinoko/legacy_memory.hpp"
#include <cstddef>
#include <type_traits>

namespace kinoko::act {
// A clone is returned with its own lifetime. Resources have extra methods
// before Clone, unlike keys, timelines, layers and layouts.
template<class T> T* clone_owned(T* source) {
    using Clone = T* (__thiscall *)(T*);
    constexpr size_t slot = std::is_same_v<T, KinokoActResource> ? 9 : 5;
    const auto* methods = legacy::load<const unsigned char*>(source);
    return legacy::load<Clone>(methods + slot * sizeof(void*))(source);
}

inline void bind_layout_to_layer(KinokoActLayout* layout, KinokoActLayer* layer) {
    if (!layout) return;
    using Bind = int32_t (__thiscall *)(KinokoActLayout*, KinokoActLayer*);
    const auto* methods = legacy::load<const unsigned char*>(layout);
    legacy::load<Bind>(methods + 6 * sizeof(void*))(layout, layer);
}

// ISerializable::Dispose (+12) and CAct's deleting destructor (+16) are
// different contracts. Layout slot +16 is RTTI, NOT a deleting destructor.
template<class T> void dispose_owned(T *value) {
    if (!value) return;
    using Dispose = void (__thiscall *)(T *);
    const auto *methods = legacy::load<const unsigned char *>(value);
    legacy::load<Dispose>(methods + 3 * sizeof(void *))(value);
}
inline void delete_document(KinokoActDocument *value) {
    if (!value) return;
    using Delete = void (__thiscall *)(KinokoActDocument *, int);
    const auto *methods = legacy::load<const unsigned char *>(value);
    legacy::load<Delete>(methods + 4 * sizeof(void *))(value, 1);
}
struct DocumentDeleter { void operator()(KinokoActDocument *p) const { delete_document(p); } };
template<class T> struct OwnedDeleter { void operator()(T *p) const { dispose_owned(p); } };
}
