#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <atomic>
#include <bit>
#include <cstdio>
#include <vise.hpp>
#include <vise/game_ui.hpp>

namespace {
vise::Host host;
vise_handle_t entry{}, ticker{};
vise_gameui_api_v1 ui{};
uint64_t page{};
std::atomic<bool> requested{false}, stopping{false}, handoffNeeded{false};
HANDLE handoff{};
bool help{}, active{};
ULONGLONG retryAt{};
ULONGLONG timerStart{};
char statusText[128]{};

const char* status() {
    auto seconds = (GetTickCount64() - timerStart) / 1000;
    std::snprintf(statusText, sizeof statusText, "Menu timer: %02llu:%02llu:%02llu. VISE connected.",
                  seconds / 3600, (seconds / 60) % 60, seconds % 60);
    return statusText;
}

bool gameFocused(HWND window) {
    DWORD pid{};
    GetWindowThreadProcessId(window, &pid);
    return window && window == GetForegroundWindow() && pid == GetCurrentProcessId();
}

DWORD WINAPI dismissRoot(void* data) {
    HWND window = static_cast<HWND>(data);
    Sleep(160);
    if (stopping || !handoffNeeded || !gameFocused(window)) return 0;
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wScan = WORD(MapVirtualKeyW(VK_ESCAPE, MAPVK_VK_TO_VSC));
    input.ki.dwFlags = KEYEVENTF_SCANCODE;
    if (SendInput(1, &input, sizeof input) == 1) {
        Sleep(60);
        input.ki.dwFlags |= KEYEVENTF_KEYUP;
        SendInput(1, &input, sizeof input);
    }
    return 0;
}

int32_t VISE_CALL selected(void*, vise_handle_t) {
    if (requested.exchange(true)) return 1;
    handoffNeeded = true;
    if (handoff) {
        if (WaitForSingleObject(handoff, 0) != WAIT_OBJECT_0) return 1;
        CloseHandle(handoff);
        handoff = nullptr;
    }
    HWND window = GetForegroundWindow();
    if (gameFocused(window)) handoff = CreateThread(nullptr, 0, dismissRoot, window, 0, nullptr);
    return 1;
}

bool connectUi() {
    using Query = int(VISE_CALL*)(void*, uint32_t);
    HMODULE module = GetModuleHandleW(L"vise_core.dll");
    auto proc = module ? GetProcAddress(module, "vise_core_get_gameui_api") : nullptr;
    return proc && std::bit_cast<Query>(proc)(&ui, sizeof ui) && ui.available &&
           ui.page_show && ui.page_poll && ui.page_close && ui.page_update_buttons;
}

void closePage() {
    if (page) ui.page_close(ui.ctx, page);
    page = 0;
    if (entry.id) host.set_pause_page_active(entry, false);
    help = false;
    active = false;
    handoffNeeded = false;
}

void VISE_CALL tick(void*, double) {
    ULONGLONG now = GetTickCount64();
    if (!ui.available && now >= retryAt) {
        retryAt = now + 2000;
        connectUi();
    }
    if (!ui.available || !ui.page_show || !ui.page_poll) return;
    if (!entry.id && now >= retryAt) {
        retryAt = now + 2000;
        host.register_pause_entry("Fun", selected, nullptr, nullptr, &entry);
    }
    if (requested.exchange(false)) {
        help = false;
        active = true;
        host.set_pause_page_active(entry, true);
    }
    if (!active) return;
    if (!page) {
        const char* buttons[] = {"Help", "Reset timer", "Back"};
        if (ui.page_show(ui.ctx, "Fun Starter", status(),
                         buttons, 3, 36, 2, &page) != VISE_OK || !page) {
            active = false;
            closePage();
            return;
        }
        handoffNeeded = false;
    }
    int32_t slot{};
    auto result = ui.page_poll(ui.ctx, page, &slot);
    if (result == VISE_ERR_NOT_FOUND || slot == 3) { active = false; closePage(); return; }
    if (result == VISE_OK && (slot == 1 || slot == 2)) {
        if (slot == 1) help = !help;
        if (slot == 2) { timerStart = GetTickCount64(); help = false; }
        const char* buttons[] = {help ? "Status" : "Help", "Reset timer", "Back"};
        ui.page_update_buttons(ui.ctx, page, "Fun Starter", help
            ? "The timer starts when the plugin loads. Use Reset timer to start it again."
            : status(), buttons, 3);
    }
}
}

VISE_PLUGIN_ENTRY(const vise_host_api_v1* api, vise_plugin_info_v1* info) {
    auto result = vise::fill_info(info, "Fun Starter", "1.5.1", "Fun");
    if (result != VISE_OK) return result;
    host = vise::Host(api);
    if (host.check() != VISE_OK) return VISE_ERR_NOT_SUPPORTED;
    timerStart = GetTickCount64();
    return host.register_tick(tick, nullptr, &ticker);
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* api) {
    if (host.get() != api) return;
    stopping = true;
    host.unregister_tick(ticker);
    if (handoff) { WaitForSingleObject(handoff, INFINITE); CloseHandle(handoff); }
    closePage();
    if (entry.id) host.unregister_pause_entry(entry);
}
