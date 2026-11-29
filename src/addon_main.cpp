#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <reshade.hpp>

#include "stereo3d_bridge_protocol.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

extern "C" __declspec(dllexport) const char *NAME = "Vibepollo Stereo3D Bridge";
extern "C" __declspec(dllexport) const char *DESCRIPTION =
    "Syncs Vibepollo host and 3DS/client live 3D controls with ReShade SuperDepth3D";

namespace {

std::atomic<bool> g_running{false};
std::mutex g_worker_mutex;
std::thread g_worker;
int g_active_runtimes = 0;
std::mutex g_state_mutex;
reshade_vibepollo::BridgeState g_state;
std::atomic<std::uint64_t> g_state_seq{1};

std::mutex g_runtime_mutex;
std::uint64_t g_applied_seq = 0;
std::string g_last_applied_preprocess;

int resolve_bridge_port() {
    const char *env = std::getenv("SUNSHINE_STEREO3D_BRIDGE_PORT");
    if (env != nullptr && *env != '\0') {
        const int port = std::atoi(env);
        if (port > 0 && port <= 65535) {
            return port;
        }
    }
    return 47995;
}

std::string current_exe_basename() {
    char path[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (len == 0) {
        return "game.exe";
    }
    std::string_view sv(path, len);
    const std::size_t slash = sv.find_last_of("\\/");
    if (slash != std::string_view::npos) {
        sv.remove_prefix(slash + 1);
    }
    return std::string(sv);
}

std::string json_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
        }
        if (static_cast<unsigned char>(c) >= 0x20) {
            out.push_back(c);
        }
    }
    return out;
}

void seed_initial_state_from_env() {
    using namespace reshade_vibepollo;
    BridgeState initial;
    if (const char *out_env = std::getenv("SUNSHINE_STEREO3D_OUTPUT");
        out_env != nullptr && *out_env != '\0') {
        initial.output = lower_ascii(out_env);
        if (initial.output != "off") {
            initial.stream_active = true;
            initial.enabled = true;
        }
    }
    if (const char *sep_env = std::getenv("SUNSHINE_STEREO3D_SEPARATION");
        sep_env != nullptr && *sep_env != '\0') {
        char *end = nullptr;
        const float v = std::strtof(sep_env, &end);
        if (end != sep_env && std::isfinite(v)) {
            initial.separation = std::clamp(v, 0.005f, 0.080f);
        }
    }
    if (const char *conv_env = std::getenv("SUNSHINE_STEREO3D_CONVERGENCE");
        conv_env != nullptr && *conv_env != '\0') {
        char *end = nullptr;
        const float v = std::strtof(conv_env, &end);
        if (end != conv_env && std::isfinite(v)) {
            initial.convergence = std::clamp(v, 0.0f, 1.0f);
        }
    }
    if (const char *hud_env = std::getenv("SUNSHINE_STEREO3D_HUD_FLATTEN");
        hud_env != nullptr && *hud_env != '\0') {
        initial.hud_flatten = (std::atoi(hud_env) != 0);
    }
    std::lock_guard<std::mutex> lock(g_state_mutex);
    g_state = std::move(initial);
    g_state_seq.fetch_add(1, std::memory_order_release);
}

void bridge_worker_loop() {
    WSADATA wsa_data{};
    const bool wsa_ok = (WSAStartup(MAKEWORD(2, 2), &wsa_data) == 0);
    const int port = resolve_bridge_port();
    const std::string app_name = json_escape(current_exe_basename());
    const unsigned long pid = static_cast<unsigned long>(GetCurrentProcessId());

    while (g_running.load(std::memory_order_acquire)) {
        SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1000));
            continue;
        }

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(static_cast<u_short>(port));
        inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

        if (connect(sock, reinterpret_cast<const sockaddr *>(&addr), sizeof(addr)) != 0) {
            closesocket(sock);
            for (int i = 0; i < 10 && g_running.load(std::memory_order_acquire); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            continue;
        }

        DWORD recv_timeout_ms = 500;
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO,
                   reinterpret_cast<const char *>(&recv_timeout_ms),
                   sizeof(recv_timeout_ms));

        char hello_buf[512];
        const int hello_len = std::snprintf(
            hello_buf, sizeof(hello_buf),
            "{\"type\":\"hello\",\"name\":\"reshade\",\"app\":\"%s\",\"shader\":\"SuperDepth3D.fx\",\"pid\":%lu}\n",
            app_name.c_str(), pid);
        if (hello_len > 0) {
            send(sock, hello_buf, hello_len, 0);
        }

        std::string rx_buffer;
        char chunk[2048];
        while (g_running.load(std::memory_order_acquire)) {
            const int n = recv(sock, chunk, sizeof(chunk), 0);
            if (n > 0) {
                rx_buffer.append(chunk, static_cast<std::size_t>(n));
                std::size_t nl = std::string::npos;
                while ((nl = rx_buffer.find('\n')) != std::string::npos) {
                    std::string line = rx_buffer.substr(0, nl);
                    rx_buffer.erase(0, nl + 1);
                    if (!line.empty() && line.back() == '\r') {
                        line.pop_back();
                    }
                    reshade_vibepollo::BridgeState next_state;
                    {
                        std::lock_guard<std::mutex> lock(g_state_mutex);
                        next_state = g_state;
                    }
                    if (reshade_vibepollo::parse_bridge_state_line(line, next_state)) {
                        {
                            std::lock_guard<std::mutex> lock(g_state_mutex);
                            g_state = next_state;
                        }
                        g_state_seq.fetch_add(1, std::memory_order_release);
                    }
                }
            } else if (n == 0) {
                break;
            } else {
                const int err = WSAGetLastError();
                if (err == WSAETIMEDOUT || err == WSAEWOULDBLOCK) {
                    continue;
                }
                break;
            }
        }

        closesocket(sock);
        for (int i = 0; i < 5 && g_running.load(std::memory_order_acquire); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }

    if (wsa_ok) {
        WSACleanup();
    }
}

void apply_superdepth3d_state(reshade::api::effect_runtime *runtime,
                              const reshade_vibepollo::SuperDepth3DParams &params) {
    if (runtime == nullptr) {
        return;
    }

    std::vector<std::string> matched_effect_names;
    struct EnumCtx {
        bool enable = false;
        std::vector<std::string> *effects = nullptr;
    } ctx{params.enable_technique, &matched_effect_names};

    runtime->enumerate_techniques(
        nullptr,
        [](reshade::api::effect_runtime *rt, reshade::api::effect_technique tech, void *user_data) {
            auto *c = static_cast<EnumCtx *>(user_data);
            char tech_name[256] = {};
            rt->get_technique_name(tech, tech_name);
            if (!reshade_vibepollo::is_superdepth3d_technique_name(tech_name)) {
                return;
            }
            if (rt->get_technique_state(tech) != c->enable) {
                rt->set_technique_state(tech, c->enable);
            }
            char effect_name[256] = {};
            rt->get_technique_effect_name(tech, effect_name);
            if (effect_name[0] != '\0') {
                const std::string eff(effect_name);
                if (std::find(c->effects->begin(), c->effects->end(), eff) == c->effects->end()) {
                    c->effects->push_back(eff);
                }
            }
        },
        &ctx);

    if (matched_effect_names.empty()) {
        matched_effect_names.emplace_back("SuperDepth3D.fx");
    }

    const char *want_rgbd = params.use_2d_plus_depth ? "1" : "0";
    for (const std::string &eff_name : matched_effect_names) {
        char cur_val[64] = {};
        if (runtime->get_preprocessor_definition_for_effect(eff_name.c_str(), "Use_2D_Plus_Depth", cur_val)) {
            if (std::strcmp(cur_val, want_rgbd) != 0) {
                runtime->set_preprocessor_definition_for_effect(eff_name.c_str(), "Use_2D_Plus_Depth", want_rgbd);
                runtime->reload_effect_next_frame(eff_name.c_str());
            }
        } else if (params.use_2d_plus_depth != 0 && g_last_applied_preprocess != want_rgbd) {
            runtime->set_preprocessor_definition_for_effect(eff_name.c_str(), "Use_2D_Plus_Depth", want_rgbd);
            runtime->reload_effect_next_frame(eff_name.c_str());
        }

        const auto set_f = [&](const char *name, float v) {
            auto var = runtime->find_uniform_variable(eff_name.c_str(), name);
            if (var != 0) {
                runtime->set_uniform_value_float(var, &v, 1);
            }
        };
        const auto set_i = [&](const char *name, int32_t v) {
            auto var = runtime->find_uniform_variable(eff_name.c_str(), name);
            if (var != 0) {
                runtime->set_uniform_value_int(var, &v, 1);
            }
        };
        const auto set_b = [&](const char *name, bool v) {
            auto var = runtime->find_uniform_variable(eff_name.c_str(), name);
            if (var != 0) {
                runtime->set_uniform_value_bool(var, &v, 1);
            }
        };

        set_f("Depth_Adjustment", params.depth_adjustment);
        set_f("Zero_Parallax_Distance", params.zero_parallax_distance);
        set_i("Depth_Map", params.depth_map);
        set_i("Depth_Map_View", params.depth_map_view);
        set_i("Stereoscopic_Mode", params.stereoscopic_mode);
        set_b("Eye_Swap", params.eye_swap);
    }
    g_last_applied_preprocess = want_rgbd;
}

void sync_runtime_if_needed(reshade::api::effect_runtime *runtime, bool force) {
    const std::uint64_t seq = g_state_seq.load(std::memory_order_acquire);
    std::lock_guard<std::mutex> rt_lock(g_runtime_mutex);
    if (!force && g_applied_seq == seq) {
        return;
    }

    reshade_vibepollo::BridgeState snapshot;
    {
        std::lock_guard<std::mutex> lock(g_state_mutex);
        snapshot = g_state;
    }
    const auto params = reshade_vibepollo::map_state_to_superdepth3d(snapshot);
    apply_superdepth3d_state(runtime, params);
    g_applied_seq = seq;
}

void ensure_worker_started() {
    std::lock_guard<std::mutex> lock(g_worker_mutex);
    if (!g_running.load(std::memory_order_acquire) && !g_worker.joinable()) {
        g_running.store(true, std::memory_order_release);
        g_worker = std::thread(bridge_worker_loop);
    }
}

void stop_worker() {
    std::thread worker_to_join;
    {
        std::lock_guard<std::mutex> lock(g_worker_mutex);
        g_running.store(false, std::memory_order_release);
        if (g_worker.joinable()) {
            worker_to_join = std::move(g_worker);
        }
    }
    if (worker_to_join.joinable()) {
        worker_to_join.join();
    }
}

void on_init_effect_runtime(reshade::api::effect_runtime *runtime) {
    {
        std::lock_guard<std::mutex> lock(g_worker_mutex);
        ++g_active_runtimes;
    }
    ensure_worker_started();
    sync_runtime_if_needed(runtime, true);
}

void on_destroy_effect_runtime(reshade::api::effect_runtime *) {
    bool should_stop = false;
    {
        std::lock_guard<std::mutex> lock(g_worker_mutex);
        if (g_active_runtimes > 0) {
            --g_active_runtimes;
        }
        should_stop = (g_active_runtimes == 0);
    }
    if (should_stop) {
        stop_worker();
    }
}

void on_reloaded_effects(reshade::api::effect_runtime *runtime) {
    sync_runtime_if_needed(runtime, true);
}

void on_begin_effects(reshade::api::effect_runtime *runtime,
                      reshade::api::command_list *,
                      reshade::api::resource_view,
                      reshade::api::resource_view) {
    ensure_worker_started();
    sync_runtime_if_needed(runtime, false);
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD fdwReason, LPVOID lpvReserved) {
    switch (fdwReason) {
        case DLL_PROCESS_ATTACH:
            DisableThreadLibraryCalls(hModule);
            if (!reshade::register_addon(hModule)) {
                return FALSE;
            }
            seed_initial_state_from_env();
            reshade::register_event<reshade::addon_event::init_effect_runtime>(on_init_effect_runtime);
            reshade::register_event<reshade::addon_event::destroy_effect_runtime>(on_destroy_effect_runtime);
            reshade::register_event<reshade::addon_event::reshade_reloaded_effects>(on_reloaded_effects);
            reshade::register_event<reshade::addon_event::reshade_begin_effects>(on_begin_effects);
            break;

        case DLL_PROCESS_DETACH:
            g_running.store(false, std::memory_order_release);
            {
                std::lock_guard<std::mutex> lock(g_worker_mutex);
                if (g_worker.joinable()) {
                    g_worker.detach();
                }
            }
            if (lpvReserved == nullptr) {
                reshade::unregister_event<reshade::addon_event::init_effect_runtime>(on_init_effect_runtime);
                reshade::unregister_event<reshade::addon_event::destroy_effect_runtime>(on_destroy_effect_runtime);
                reshade::unregister_event<reshade::addon_event::reshade_reloaded_effects>(on_reloaded_effects);
                reshade::unregister_event<reshade::addon_event::reshade_begin_effects>(on_begin_effects);
                reshade::unregister_addon(hModule);
            }
            break;
    }
    return TRUE;
}
