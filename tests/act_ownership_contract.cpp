// Production destructors with observable virtual callbacks.
#include "kinoko/act_document.h"
#include "kinoko/act_document_records.hpp"
#include "kinoko/act_ownership.hpp"
#include "kinoko/act_layer_lifecycle.h"
#include "kinoko/act_layer_storage.hpp"
#include "kinoko/act_resource_records.hpp"
#include "kinoko/act_resource.h"
#include "kinoko/act_runtime.h"
#include "kinoko/act_key_records.hpp"
#include "kinoko/act_array.h"
#include "kinoko/act_list.h"
#include "kinoko/act_host.h"
#include "kinoko/stage_records.hpp"
#include "kinoko/squirrel_game_objects.h"
#include "kinoko/squirrel_pair.hpp"
#include "kinoko/sqrat_object_bridge.h"
#include <cstdlib>
#include <cstdio>
#include <vector>
using namespace kinoko::act;
#define REQUIRE(x) do { if (!(x)) { std::fprintf(stderr,"ownership line %d: %s\n",__LINE__,#x); std::abort(); } } while(0)
namespace {
std::vector<int> events;
DocumentRecord *observed_document;
LayerStorageRecord *observed_layer;
struct Payload { const void *methods; int id; };
void __fastcall dispose(Payload *value, void *) {
    events.push_back(value->id);
    if (observed_document) {
        REQUIRE(observed_document->layers.storage);
        REQUIRE(observed_document->resources.storage);
    }
    if (observed_layer) {
        REQUIRE(observed_layer->keys.head && observed_layer->timelines.head);
        REQUIRE(observed_layer->script.bytes); // embedded script still alive
    }
}
struct Clone {
    const void* methods;
    RuntimeRecord* runtime;
    SQVM* vm;
    int32_t table[2];
};
void __fastcall destroy_clone(KinokoActDocument *document, void *, int flags) {
    REQUIRE(flags == 1); events.push_back(9);
    const auto& clone = *reinterpret_cast<Clone*>(document);
    if (clone.vm) REQUIRE(kinoko_bind_act_resource_root(clone.runtime, clone.vm, clone.table));
}
KinokoActDocument *__fastcall clone_document(KinokoActDocument *,void *) {
    events.push_back(8);return kinoko_act_document_create();
}
const void *source_methods[] = {nullptr,nullptr,nullptr,nullptr,nullptr,reinterpret_cast<void *>(clone_document)};
const void *payload_methods[] = {nullptr,nullptr,nullptr,reinterpret_cast<void *>(dispose)};
const void *clone_methods[] = {nullptr,nullptr,nullptr,nullptr,reinterpret_cast<void *>(destroy_clone)};
}
extern "C" int kinoko_test_act_ownership_chain() {
    auto *document = kinoko_act_document_create();
    REQUIRE(document);
    observed_document = reinterpret_cast<DocumentRecord *>(document);
    Payload layer{payload_methods,1}, resource{payload_methods,2};
    kinoko_act_array_append(&observed_document->layers, &layer);
    kinoko_act_array_append(&observed_document->resources, &resource);
    delete_document(document);
    observed_document=nullptr;
    REQUIRE((events==std::vector<int>{1,2}));

    // Reverse array destruction, independently observable per document.
    auto *allocation=static_cast<unsigned char *>(std::malloc(4+2*sizeof(DocumentRecord)));
    *reinterpret_cast<uint32_t *>(allocation)=2;
    auto *documents=reinterpret_cast<DocumentRecord *>(allocation+4);
    Payload first{payload_methods,3},last{payload_methods,4};
    for(int i=0;i<2;++i) {
        kinoko_act_document_initialize(reinterpret_cast<KinokoActDocument *>(documents+i));
        kinoko_act_array_append(&documents[i].layers, i ? &last : &first);
    }
    kinoko_destroy_cact_with_flags(reinterpret_cast<KinokoActDocument*>(documents), 3);
    REQUIRE((events==std::vector<int>{1,2,4,3}));

    // Key owns a layout whose slot 4 is deliberately absent (not a CAct dtor).
    auto *key=static_cast<KeyRecord *>(std::calloc(1,sizeof(KeyRecord)));
    key->methods=kinoko_act_host_symbols()->key_vtable;
    key->script_name.capacity=15;
    Payload layout{payload_methods,5};
    key->layout=reinterpret_cast<KinokoActLayout *>(&layout);
    dispose_owned(reinterpret_cast<KinokoActKey *>(key));
    REQUIRE(events.back()==5);

    auto *storage=static_cast<LayerStorageRecord *>(std::malloc(sizeof(LayerStorageRecord)));
    REQUIRE(kinoko_act_layer_initialize(reinterpret_cast<KinokoActLayer *>(storage),nullptr));
    observed_layer=storage;
    REQUIRE(storage->script.bytes);
    Payload key_payload{payload_methods,6},timeline{payload_methods,7};
    REQUIRE(kinoko_act_append_list(&storage->keys.head, &key_payload));
    REQUIRE(kinoko_act_append_list(&storage->timelines.head, &timeline));
    dispose_owned(reinterpret_cast<KinokoActLayer *>(storage));
    observed_layer=nullptr;
    REQUIRE((events==std::vector<int>{1,2,4,3,5,6,7}));

    RuntimeRecord runtime{};
    auto* player = reinterpret_cast<KinokoActRuntime*>(&runtime);
    REQUIRE(kinoko_act_runtime_initialize(player, nullptr));
    Clone clone{clone_methods, &runtime, sq_open(64), {}};
    REQUIRE(clone.vm && kinoko_sqrat_new_table(clone.vm, clone.table));
    runtime.active_document=reinterpret_cast<KinokoActDocument *>(&clone);
    kinoko_act_runtime_dispose(player);
    REQUIRE(events.back()==9 && !runtime.active_document && !runtime.vm && runtime.environment[0] == OT_NULL);
    auto table = kinoko::script::pair::read(clone.table);
    REQUIRE(sq_release(clone.vm, &table) == SQTrue);
    sq_close(clone.vm);
    clone.vm = nullptr;
    REQUIRE(kinoko_act_runtime_initialize(player, nullptr));
    Payload source{source_methods,0};
    KinokoActSourceHolder holder{reinterpret_cast<KinokoActDocument *>(&source)};
    runtime.source_holder=&holder;
    runtime.active_document=reinterpret_cast<KinokoActDocument *>(&clone);
    REQUIRE(kinoko_bind_act_resource_object(player));
    REQUIRE(events[events.size()-2]==8 && events.back()==9);
    REQUIRE(runtime.active_document && runtime.active_document != holder.document);
    REQUIRE(runtime.active_holder->document==runtime.active_document);
    kinoko_act_runtime_dispose(player);
    return 0;
}
