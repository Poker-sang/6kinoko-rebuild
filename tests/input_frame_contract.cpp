#include "kinoko/input_devices.h"
#include "allocation_failure.hpp"
#include <cstdio>
#include <cstring>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "input frame line %d\n", __LINE__); return 1; } } while (0)
static int32_t order[8];
static unsigned calls;
static KinokoInputManager* retiring;
static unsigned released_after_borrows;
static KinokoInputDevice* __fastcall destroy(KinokoInputDevice* device, void*, unsigned char flags) {
    if (!retiring->keys.keys && !retiring->cluster.devices) ++released_after_borrows;
    return kinoko_input_device_delete(device, nullptr, flags);
}
extern "C" {
unsigned char kinoko_keyboard_state[256]{};
void* kinoko_sqplus_object_assign(void* destination, const void* source) {
    std::memcpy(destination, source, 12); return destination;
}
int32_t __fastcall kinoko_input_device_update(KinokoInputDevice* device, void*) {
    order[calls++] = device->assignment.id;
    return 0;
}
}
static int32_t __fastcall cluster_update(KinokoInputDevice* device, void*) {
    order[calls++] = 999;
    for (int i = 0; i < 14; ++i) device->state.counts[i] = 70 + i;
    for (int i = 0; i < 4; ++i) device->state.released[i + 2] = static_cast<uint8_t>(i & 1);
    // A key changed in the virtual cluster callback must reach this frame.
    kinoko_keyboard_state[10] = 0x80;
    return 0;
}
int main() {
    using kinoko::test::allocations_before_failure;
    KinokoInputManager manager{};
    manager.script_object[0] = 0x42;
    // Retry on the same storage after failing each allocation in turn.
    for (int failure = 0; ; ++failure) {
        allocations_before_failure = failure;
        kinoko_input_manager_construct_devices(&manager, 2);
        if (manager.devices) {
            CHECK(failure >= 3 && allocations_before_failure == 0);
            allocations_before_failure = -1;
            break;
        }
        CHECK(allocations_before_failure == -1 && !manager.cluster.devices && !manager.keys.keys);
        CHECK(manager.script_object[0] == 0x42 && kinoko_input_manager_update(&manager) == 0);
        kinoko_input_manager_destroy_devices(&manager);
    }
    CHECK(manager.script_object[0] == 0x42);
    CHECK(kinoko_input_devices_size(&manager) == 2);
    CHECK(kinoko_input_cluster_size(&manager.cluster) == 3);
    CHECK(kinoko_input_cluster_at(&manager.cluster, 0) == kinoko_input_devices_at(&manager, 0));
    CHECK(kinoko_input_cluster_at(&manager.cluster, 2) == &manager.keyboard);
    CHECK(manager.keyboard.assignment.id == 255 && manager.keyboard.assignment.up == 200);
    CHECK(manager.keyboard.assignment.buttons[3] == 45 && manager.keyboard.assignment.buttons[6] == 255);
    CHECK(manager.keyboard.assignment.buttons[7] == 0 && kinoko_input_devices_at(&manager, 1)->assignment.buttons[11] == 11);
    CHECK(kinoko_input_keys_size(&manager.keys) == 22);
    CHECK(kinoko_input_keys_at(&manager.keys, 0) == 59 && kinoko_input_keys_at(&manager.keys, 21) == 11);
    const KinokoInputDeviceMethods cluster_methods{
        kinoko_input_cluster_methods.destroy,
        reinterpret_cast<decltype(KinokoInputDeviceMethods::update)>(cluster_update)};
    manager.cluster.device.methods = &cluster_methods;
    kinoko_keyboard_state[11] = kinoko_keyboard_state[2] = 0x80;
    CHECK(kinoko_input_manager_update(&manager) == 1);
    CHECK(calls == 4 && order[0] == 0 && order[1] == 1 && order[2] == 255 && order[3] == 999);
    CHECK(manager.published.x == 70 && manager.published.y == 71);
    for (int i = 0; i < 6; ++i) CHECK(manager.published.buttons[i] == 72 + i);
    for (int i = 0; i < 4; ++i) CHECK(manager.published.released[i] == (i & 1));
    CHECK(manager.published.digits[0] == 1 && manager.published.digits[1] == 1 && manager.published.digits[9] == 1);
    for (int i = 2; i < 9; ++i) CHECK(manager.published.digits[i] == 0);
    CHECK(kinoko_input_manager_update(nullptr) == 0 && calls == 4);
    const KinokoInputDeviceMethods observed{
        reinterpret_cast<decltype(KinokoInputDeviceMethods::destroy)>(destroy), nullptr};
    retiring = &manager;
    for (unsigned i = 0; i < 2; ++i) kinoko_input_devices_at(&manager, i)->methods = &observed;
    kinoko_input_manager_destroy_devices(&manager);
    kinoko_input_manager_destroy_devices(&manager);
    CHECK(released_after_borrows == 2 && manager.script_object[0] == 0x42);
    CHECK(!manager.devices && !manager.cluster.devices && !manager.keys.keys);
    kinoko_input_manager_construct_devices(&manager, 0);
    CHECK(manager.devices && kinoko_input_devices_size(&manager) == 0);
    CHECK(kinoko_input_cluster_size(&manager.cluster) == 1);
    CHECK(kinoko_input_cluster_at(&manager.cluster, 0) == &manager.keyboard);
    kinoko_input_manager_destroy_devices(&manager);
    return 0;
}
