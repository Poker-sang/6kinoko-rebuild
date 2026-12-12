#include "kinoko/act_document.h"
#include "kinoko/act_document_records.hpp"
#include "kinoko/act_resource_records_io.hpp"
#include "kinoko/legacy_memory.hpp"
#include "kinoko/legacy_method_entries.h"
#include "kinoko/render_target.h"
#include <cstring>

namespace {
using namespace kinoko::act;
using kinoko::legacy::load;
// The existing QueryType port compares the decorated name at descriptor+8.
// These descriptors are data for that ABI, never compiler type_info objects.
template<size_t N> struct TypeDescriptor { void *table, *cache; char name[N]; };
const TypeDescriptor<sizeof(".?AVCActResource2D@@")> texture{{}, {}, ".?AVCActResource2D@@"};
const TypeDescriptor<sizeof(".?AVCActRenderTarget@@")> target{{}, {}, ".?AVCActRenderTarget@@"};
const TypeDescriptor<sizeof(".?AVCActResourceMesh@@")> mesh{{}, {}, ".?AVCActResourceMesh@@"};
const TypeDescriptor<sizeof(".?AVCActResourceChip@@")> chip{{}, {}, ".?AVCActResourceChip@@"};
struct ResourceMethods {
    void *write, *read;
    decltype(&kinoko_method_query_serializable) query;
    void *middle[7];
    decltype(&kinoko_method_load_resource_texture) load;
    decltype(&kinoko_method_unload_resource_texture) unload;
    decltype(&kinoko_method_create_render_target) create;
};
struct DocumentMethods {
    void *preceding[6];
    decltype(&kinoko_method_load_act_resources) load_resources;
};
static_assert(offsetof(ResourceMethods, query) == 8);
static_assert(offsetof(ResourceMethods, load) == 40);
static_assert(offsetof(ResourceMethods, unload) == 44);
static_assert(offsetof(ResourceMethods, create) == 48);
static_assert(offsetof(DocumentMethods, load_resources) == 24);

// Resource types implement different lengths of this table. Read only the
// requested slot, including when a query returns a different receiver.
template<class Method>
Method method(ResourceRecord* resource, Method ResourceMethods::* slot) {
    return kinoko::native::RecordView<ResourceMethods>(load<void*>(resource)).get(slot);
}

ResourceRecord* query(ResourceRecord* resource, const void* type) {
    ResourceRecord* converted = nullptr;
    const auto result = method(resource, &ResourceMethods::query)(resource, nullptr, type, &converted);
    return static_cast<uint8_t>(result) ? converted : nullptr;
}

int32_t load_resource(ResourceRecord* resource, const char* prefix) {
    return method(resource, &ResourceMethods::load)(resource, nullptr, prefix);
}

// A virtual call can replace or clear the whole array. Only the logical
// position survives, and a failed item must not suppress later callbacks.
template<class Visit>
uint8_t visit_resources(DocumentView view, Visit visit) {
    uint8_t result = 1;
    for (int32_t index = 0; ; ++index) {
        const auto entries = view.get(&DocumentRecord::resources);
        int32_t count;
        if (!entries.checked_count(count)) return 0;
        if (index >= count) return result;
        auto* resource = entries.unchecked_at(index);
        if (!resource) result = 0;
        else result &= static_cast<uint8_t>(visit(resource, index));
    }
}

uint8_t transition_resources(KinokoActDocument* document, bool suspend) {
    const DocumentView view(document);
    const auto old = view.get(&DocumentRecord::resources_suspended);
    if (old == static_cast<uint8_t>(suspend)) return 0;
    view.set(&DocumentRecord::resources_suspended, static_cast<uint8_t>(suspend));
    const kinoko::legacy::StringView path(view.bytes(&DocumentRecord::resource_path));
    return visit_resources(view, [&](ResourceRecord* resource, int32_t index) -> int32_t {
        if (auto* image = query(resource, &texture)) {
            return suspend ? method(image, &ResourceMethods::unload)(image, nullptr)
                           : load_resource(image, path.data());
        }
        // Only textures transition. Other recognized types are skipped, and
        // each subsequent query reads the slot again as in the original pass.
        const void* const other_types[] = {&target, &mesh, &chip};
        for (const auto* type : other_types) {
            const auto entries = view.get(&DocumentRecord::resources);
            int32_t count;
            if (!entries.checked_count(count) || index >= count) return 0;
            auto* current = entries.unchecked_at(index);
            if (!current) return 0;
            if (query(current, type)) return 1;
        }
        return 0;
    });
}
} // namespace

extern "C" int32_t kinoko_act_document_load_resources(KinokoActDocument* document, const char* prefix) {
    const auto* table = DocumentView(document).get(&DocumentRecord::vtable);
    return static_cast<uint8_t>(load<DocumentMethods>(table).load_resources(document, nullptr, prefix));
}

extern "C" int32_t __fastcall kinoko_method_load_act_resources(
    KinokoActDocument* document, void*, const char* prefix) {
    const DocumentView view(document);
    const kinoko::legacy::StringView path(view.bytes(&DocumentRecord::resource_path));
    if (prefix) path.assign(prefix, static_cast<uint32_t>(std::strlen(prefix)));
    return visit_resources(view, [&](ResourceRecord* resource, int32_t) -> int32_t {
        const char* directory = prefix ? prefix : path.data();
        if (auto* image = query(resource, &texture)) return load_resource(image, directory);
        if (auto* surface = query(resource, &target)) {
            const TextureResourceFields fields(surface);
            return method(surface, &ResourceMethods::create)(surface, nullptr,
                fields.get(&TextureResourceRecord::width), fields.get(&TextureResourceRecord::height));
        }
        if (auto* model = query(resource, &mesh)) return load_resource(model, directory);
        if (auto* tiles = query(resource, &chip)) return load_resource(tiles, directory);
        return 0;
    });
}

extern "C" int32_t __fastcall kinoko_method_suspend_act_resources(KinokoActDocument* document, void*) {
    return transition_resources(document, true);
}
extern "C" int32_t __fastcall kinoko_method_resume_act_resources(KinokoActDocument* document, void*) {
    return transition_resources(document, false);
}
