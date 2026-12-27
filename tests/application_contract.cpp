#include "kinoko/critical_section.h"
#include "kinoko/application.h"
#include "kinoko/base_utilities.h"
#include "kinoko/game_runtime.h"
#include "kinoko/direct_input.h"
#include "kinoko/timer_events.h"
#include "kinoko/application_runtime.hpp"
#include "kinoko/renderer.h"
#include "kinoko/scene_queue.h"
#include "kinoko/render_target.h"
#include "kinoko/game_math.h"
#include "allocation_failure.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

namespace {
std::vector<int> device_calls;
enum StartupStep {
    ReleaseIme = 6, ReleaseAudio, ReleaseInput, StartGraphics, StartRenderer,
    StartManager, CloseDuringStart, StartTransition, CreateScene, StopManager, StopTransition,
    ReleaseSurfaces, RemoveListener, ReleaseGraphics
};
StartupStep fail_at = CreateScene;
int input_result=1, keyboard_result=1, controllers_result=1, mouse_result=1, audio_result=1;
bool window_alive_at_release = false;
int ime_messages = 0;
}
extern "C" {
KinokoRenderer kinoko_renderer{};
KinokoCriticalSection kinoko_graphics_lock{};
KinokoGraphics kinoko_graphics{};
int32_t kinoko_ime_context_slot = 0;
char kinoko_packed_assets = 0;
// The Win32 message queue, COM scope and timer period are real. Host, frame
// timer and device ports are isolated, so no game assets or hardware are used.
void kinoko_trace(const char*) {}
int32_t kinoko_application_initialize_host() { return 1; }
void kinoko_application_open_archives() {}
void kinoko_application_set_archive_mode(int32_t enabled) { kinoko_packed_assets = enabled != 0; }
const char* kinoko_application_title() { return "fixture"; }
const char* kinoko_application_error() { return "fixture"; }
void kinoko_seed_random(uint32_t) {}
int32_t kinoko_audio_initialize_device(HWND, int32_t) { device_calls.push_back(5); return audio_result; }
int32_t kinoko_audio_shutdown_device() { device_calls.push_back(ReleaseAudio); return 0; }
int32_t kinoko_graphics_create(HWND, int32_t, int32_t) {
    device_calls.push_back(StartGraphics);
    return fail_at != StartGraphics;
}
int32_t kinoko_graphics_release() { device_calls.push_back(ReleaseGraphics); return 0; }
int32_t kinoko_graphics_toggle_window() { return 0; }
HRESULT kinoko_graphics_poll() { return S_OK; }
int32_t kinoko_graphics_present() { return 0; }
int32_t kinoko_renderer_initialize() {
    device_calls.push_back(StartRenderer);
    return fail_at != StartRenderer;
}
int32_t __fastcall kinoko_renderer_before_reset(KinokoRenderer*, void*) {
    device_calls.push_back(ReleaseSurfaces);
    return 0;
}
void kinoko_remove_device_listener(KinokoDeviceListener*) { device_calls.push_back(RemoveListener); }
int32_t kinoko_ime_dispatch(int32_t, uint32_t, uint32_t, int32_t) { ++ime_messages; return 0; }
unsigned long kinoko_run_game_math(unsigned long (__stdcall *)(void*), void*) noexcept(false) { return 0; }
int32_t kinoko_process_initialize(HINSTANCE, HWND) { return 0; }
void kinoko_process_release_window(HWND) {}
int32_t kinoko_input_initialize(HWND, HINSTANCE) { device_calls.push_back(1); return input_result; }
int32_t kinoko_input_shutdown() { device_calls.push_back(ReleaseInput); return 0; }
int32_t kinoko_input_open_keyboard() { device_calls.push_back(2); return keyboard_result; }
int32_t kinoko_input_open_controllers() { device_calls.push_back(3); return controllers_result; }
int32_t kinoko_input_open_mouse() { device_calls.push_back(4); return mouse_result; }
int32_t kinoko_input_poll() { return 0; }
int32_t kinoko_ime_initialize() { return 0; }
void kinoko_ime_release(HWND window) {
    window_alive_at_release = IsWindow(window) != FALSE;
    device_calls.push_back(ReleaseIme);
}
HANDLE kinoko_frame_timer_register() { return nullptr; }
void kinoko_frame_timer_wait(HANDLE) {}
int32_t kinoko_frame_timer_unregister(HANDLE) { return 0; }
}
namespace {
using namespace kinoko::application;
std::vector<int> calls;
int32_t next_scene = 7;
LONG attempted_scene = 0;
int32_t __fastcall manager_start(Manager*, void*) {
    device_calls.push_back(StartManager);
    if (fail_at == CloseDuringStart) dispatch_message(state.config.window, WM_CLOSE, 0, 0);
    return fail_at != StartManager;
}
int32_t __fastcall manager_stop(Manager*, void*) { device_calls.push_back(StopManager); return 0; }
int32_t __fastcall transition_start(Transition*, void*) { device_calls.push_back(StartTransition); return 1; }
int32_t __fastcall transition_stop(Transition*, void*) { device_calls.push_back(StopTransition); return 0; }
Scene* __fastcall failed_scene(Manager*, void*, int32_t id) {
    InterlockedExchange(&attempted_scene, id);
    if (id == 12) throw std::bad_alloc();
    return nullptr;
}
int32_t __fastcall manager_update(Manager*, void*) { calls.push_back(1); return 0; }
int32_t __fastcall transition_update(Transition*, void*) { calls.push_back(2); return 0; }
int32_t __fastcall scene_update(Scene*, void*) { calls.push_back(3); return next_scene; }
int32_t __fastcall scene_draw(Scene*, void*) { calls.push_back(4); return 0; }
int32_t __fastcall manager_draw(Manager*, void*) { calls.push_back(5); return 1; }
int32_t __fastcall transition_draw(Transition*, void*) { calls.push_back(6); return 1; }
int32_t __fastcall scene_leave(Scene*, void*, int32_t id) { calls.push_back(100 + id); return 0; }
int32_t __fastcall scene_enter(Scene*, void*, int32_t id) { calls.push_back(200 + id); return 0; }
bool drain_on_destroy = false;
void* __fastcall scene_destroy(Scene* scene, void*, unsigned flags) {
    calls.push_back(300 + flags);
    if (drain_on_destroy) {
        drain_on_destroy = false;
        kinoko_destroy_retired_scenes();
    }
    return scene;
}
template<class T, class U> T method(U callback) { return reinterpret_cast<T>(callback); }
LRESULT CALLBACK fixture_window(HWND window, UINT message, WPARAM key, LPARAM parameter) {
    return dispatch_message(window, message, key, parameter);
}
LONG close_delivered = 0;
LONG workers_woken = 0;
DWORD WINAPI wait_for_shutdown(void* event) {
    if (WaitForSingleObject(event, 5000) == WAIT_OBJECT_0) InterlockedIncrement(&workers_woken);
    return 0;
}
DWORD WINAPI send_close(void* argument) {
    DWORD_PTR result = 1;
    if (SendMessageTimeoutA(static_cast<HWND>(argument), WM_CLOSE, 0, 0, SMTO_BLOCK, 5000, &result) && !result)
        InterlockedExchange(&close_delivered, 1);
    return 0;
}
#define CHECK(value) do { if (!(value)) { std::fprintf(stderr, "application line %d: %s\n", __LINE__, #value); return 1; } } while (0)
}
int main() {
    using namespace kinoko::application;
    InitializeCriticalSection(&kinoko_graphics_lock.native);
    for (WPARAM command : {SC_MONITORPOWER, SC_SCREENSAVE}) {
        CHECK(dispatch_message(nullptr, WM_SYSCOMMAND, command, 0) == 1);
        CHECK(dispatch_message(nullptr, WM_SYSCOMMAND, command | 0xf, 0) == 1);
    }
    Configuration devices;
    for (int failure=1; failure<=5; ++failure) {
        input_result=keyboard_result=controllers_result=mouse_result=audio_result=1;
        int* results[]={&input_result,&keyboard_result,&controllers_result,&mouse_result,&audio_result};
        *results[failure-1]=0; device_calls.clear(); state.input_initialized=false;
        CHECK(initialize_input_audio(devices)==(failure==4));
        const int last=failure==4 ? 5 : failure;
        std::vector<int> expected;
        for(int i=1;i<=last;++i) expected.push_back(i);
        CHECK(device_calls==expected && state.input_initialized==(failure!=1));
        CHECK(state.audio_initialized == (failure == 4));
        if (failure == 4) expected.push_back(ReleaseAudio);
        if (failure != 1) expected.push_back(ReleaseInput);
        kinoko_application_shutdown();
        CHECK(device_calls == expected && !state.input_initialized && !state.audio_initialized);
        kinoko_application_shutdown();
        CHECK(device_calls == expected);
    }
    input_result=0x100; device_calls.clear(); state.input_initialized=false;
    CHECK(!initialize_input_audio(devices) && device_calls==std::vector<int>{1});
    devices.input=devices.audio=0; device_calls.clear();
    CHECK(initialize_input_audio(devices) && device_calls.empty());
    devices.audio=1; audio_result=1;
    CHECK(initialize_input_audio(devices) && device_calls==std::vector<int>{5});
    kinoko_application_shutdown();
    CHECK((device_calls == std::vector<int>{5, ReleaseAudio}));
    ManagerMethods manager_methods{};
    manager_methods.initialize = method<decltype(manager_methods.initialize)>(manager_start);
    manager_methods.shutdown = method<decltype(manager_methods.shutdown)>(manager_stop);
    manager_methods.update = method<decltype(manager_methods.update)>(manager_update);
    manager_methods.draw = method<decltype(manager_methods.draw)>(manager_draw);
    manager_methods.create_scene = method<decltype(manager_methods.create_scene)>(failed_scene);
    TransitionMethods transition_methods{};
    transition_methods.initialize = method<decltype(transition_methods.initialize)>(transition_start);
    transition_methods.shutdown = method<decltype(transition_methods.shutdown)>(transition_stop);
    transition_methods.update = method<decltype(transition_methods.update)>(transition_update);
    transition_methods.draw = method<decltype(transition_methods.draw)>(transition_draw);
    // Initialization takes ownership even when a device fails before the
    // manager starts. A partially initialized manager still needs shutdown.
    struct StartupCase {
        StartupStep stop;
        std::vector<int> expected;
    };
    const StartupCase cases[] = {
        {StartGraphics, {StartGraphics}},
        {StartRenderer, {StartGraphics, StartRenderer, ReleaseGraphics}},
        {StartManager, {StartGraphics, StartRenderer, StartManager, StopManager,
            ReleaseAudio, ReleaseSurfaces, RemoveListener, ReleaseGraphics}},
        {CloseDuringStart, {StartGraphics, StartRenderer, StartManager, StopManager,
            ReleaseAudio, ReleaseSurfaces, RemoveListener, ReleaseGraphics}},
        {CreateScene, {StartGraphics, StartRenderer, StartManager, StartTransition,
            StopManager, StopTransition, ReleaseAudio, ReleaseSurfaces, RemoveListener, ReleaseGraphics}}
    };
    for (const auto& scenario : cases) {
        fail_at = scenario.stop;
        Configuration startup;
        startup.window = HWND_MESSAGE;
        startup.input = startup.audio = startup.show_cursor = 0;
        startup.initial_scene = 11;
        startup.manager = static_cast<Manager*>(std::malloc(sizeof(Manager)));
        startup.transition = static_cast<Transition*>(std::malloc(sizeof(Transition)));
        CHECK(startup.manager && startup.transition);
        startup.manager->methods = &manager_methods;
        startup.transition->methods = &transition_methods;
        device_calls.clear();
        InterlockedExchange(&state.running, 1);
        CHECK(initialize(startup) == (scenario.stop == CloseDuringStart));
        if (scenario.stop == CloseDuringStart) CHECK(!state.is_running());
        CHECK(state.com_initialized && state.cursor_hidden && !state.game_thread && !state.pending_scene);
        kinoko_application_shutdown();
        CHECK(!state.config.manager && !state.config.transition && !state.manager_started && !state.transition_started);
        CHECK(!state.com_initialized && !state.timer_period && !state.cursor_hidden);
        CHECK(!state.graphics_initialized && !state.renderer_initialized);
        CHECK(device_calls == scenario.expected);
        kinoko_application_shutdown();
        CHECK(device_calls == scenario.expected);
    }
    CHECK(attempted_scene == 11);
    SceneMethods scene_methods{};
    scene_methods.update = method<decltype(scene_methods.update)>(scene_update);
    scene_methods.draw = method<decltype(scene_methods.draw)>(scene_draw);
    scene_methods.enter = method<decltype(scene_methods.enter)>(scene_enter);
    scene_methods.leave = method<decltype(scene_methods.leave)>(scene_leave);
    scene_methods.destroy = method<decltype(scene_methods.destroy)>(scene_destroy);
    Manager manager{&manager_methods};
    Transition transition{&transition_methods};
    Scene first{&scene_methods}, second{&scene_methods};
    state.config.input = 0;
    state.config.manager = &manager; state.config.transition = &transition;
    state.current_scene = state.requested_scene = 7; state.scene = &first;
    InterlockedExchange(&state.running, 1);
    update_frame();
    CHECK((calls == std::vector<int>{1, 2, 3}));
    CHECK(state.frame_count == 1 && state.requested_scene == 7);
    calls.clear();
    CHECK(!draw_frame());
    CHECK((calls == std::vector<int>{4, 5, 6})); // No short-circuiting callbacks.
    CHECK(!kinoko_renderer.present_pending);
    calls.clear();
    state.pending_scene = &second; state.requested_scene = 9;
    activate_pending_scene();
    CHECK((calls == std::vector<int>{109, 207}));
    CHECK(state.scene == &second && !state.pending_scene && state.current_scene == 9);
    drain_on_destroy = true;
    kinoko_destroy_retired_scenes();
    CHECK(!drain_on_destroy && (calls == std::vector<int>{109, 207, 301}));
    calls.clear();
    calls.reserve(4);
    state.pending_scene = &first;
    state.requested_scene = 10;
    kinoko::test::allocations_before_failure = 0;
    activate_pending_scene();
    CHECK(kinoko::test::allocations_before_failure == -1);
    kinoko_destroy_retired_scenes();
    CHECK((calls == std::vector<int>{110, 301, 209}));
    CHECK(state.scene == &first && !state.pending_scene && state.current_scene == 10);
    next_scene = -1;
    update_frame();
    CHECK(!state.is_running() && !state.worker_failed && state.requested_scene == -1 && state.frame_count == 1);
    for (int id : {11, 12}) {
        state.requested_scene = state.current_scene;
        next_scene = id;
        InterlockedExchange(&state.worker_failed, 0);
        InterlockedExchange(&state.running, 1);
        update_frame();
        CHECK(state.load_thread && WaitForSingleObject(state.load_thread.get(), 5000) == WAIT_OBJECT_0);
        state.load_thread.reset();
        CHECK(attempted_scene == id);
        CHECK(!state.is_running() && state.worker_failed && !state.pending_scene && state.scene == &first);
    }
    state.scene = nullptr; state.config.manager = nullptr; state.config.transition = nullptr;
    // A message-only window exercises a worker's synchronous close request
    // during shutdown without creating a game window or opening any devices.
    WNDCLASSA cls{};
    cls.hInstance = GetModuleHandleA(nullptr);
    cls.lpszClassName = "KinokoApplicationContract";
    cls.lpfnWndProc = fixture_window;
    CHECK(RegisterClassA(&cls));
    HWND window = CreateWindowExA(0, cls.lpszClassName, "", 0, 0, 0, 0, 0,
        HWND_MESSAGE, nullptr, cls.hInstance, nullptr);
    CHECK(window);
    state.config.window = window;
    state.config.ime = 1;
    state.ime_initialized = state.input_initialized = state.audio_initialized = true;
    InterlockedExchange(&state.running, 1);
    InterlockedExchange(&state.worker_failed, 0);
    CHECK(SendMessageA(window, WM_CLOSE, 0, 0) == 0);
    CHECK(!state.is_running() && IsWindow(window));
    CHECK(PostMessageA(window, WM_APP, 0, 0));
    device_calls.clear();
    state.retire_event.reset(CreateEventA(nullptr, FALSE, FALSE, nullptr));
    state.display_event.reset(CreateEventA(nullptr, FALSE, FALSE, nullptr));
    CHECK(state.retire_event && state.display_event);
    state.retire_thread.reset(CreateThread(nullptr, 0, wait_for_shutdown, state.retire_event.get(), 0, nullptr));
    state.display_thread.reset(CreateThread(nullptr, 0, wait_for_shutdown, state.display_event.get(), 0, nullptr));
    CHECK(state.retire_thread && state.display_thread);
    state.game_thread.reset(CreateThread(nullptr, 0, send_close, window, 0, nullptr));
    CHECK(state.game_thread);
    kinoko_application_shutdown();
    CHECK(close_delivered && !state.worker_failed && !state.game_thread);
    CHECK(workers_woken == 2 && !state.retire_thread && !state.display_thread);
    CHECK(!state.retire_event && !state.display_event);
    const std::vector<int> releases{ReleaseIme, ReleaseAudio, ReleaseInput};
    CHECK(window_alive_at_release && device_calls == releases);
    CHECK(!state.input_initialized && !state.ime_initialized && !state.audio_initialized);
    kinoko_application_shutdown();
    CHECK(device_calls == releases && workers_woken == 2);
    MSG message{};
    CHECK(PeekMessageA(&message, window, WM_APP, WM_APP, PM_REMOVE) && message.message == WM_APP);
    const int before_destroy = ime_messages;
    CHECK(DestroyWindow(window) && ime_messages == before_destroy);
    CHECK(!PeekMessageA(&message, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE));
    state.config.window = nullptr;
    CHECK(UnregisterClassA(cls.lpszClassName, cls.hInstance));
    DeleteCriticalSection(&kinoko_graphics_lock.native);
    std::puts("PASS: typed application callbacks, transition IDs, deferred destruction and scene exit");
}

namespace kinoko::game { application::Manager *create_manager() { return nullptr; } }
