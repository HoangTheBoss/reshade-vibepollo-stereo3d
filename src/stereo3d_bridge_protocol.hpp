#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

namespace reshade_vibepollo {

struct BridgeState {
    std::uint64_t generation = 0;
    bool stream_active = false;
    bool enabled = false;
    int mode = 0;
    std::string output = "off";  // "off", "sbs", "rgbd", "tab"
    float separation = 0.035f;
    float convergence = 0.50f;
    bool hud_flatten = true;
    float hud_strength = 0.85f;
    bool depth_invert = false;
    bool depth_debug = false;
    bool eye_swap = false;
    int depth_fps = 30;
    int render_scale = 2;
    int stream_width = 0;
    int stream_height = 0;
};

struct SuperDepth3DParams {
    bool enable_technique = false;
    float depth_adjustment = 50.0f;       // SuperDepth3D: Depth_Adjustment [0..100]
    float zero_parallax_distance = 0.025f; // SuperDepth3D: Zero_Parallax_Distance [0..0.250]
    int depth_map = 0;                     // SuperDepth3D: Depth_Map (0=normal, 1=reversed)
    int depth_map_view = 0;                // SuperDepth3D: Depth_Map_View (0=off, 1=stereo depth)
    bool eye_swap = false;                 // SuperDepth3D: Eye_Swap
    int stereoscopic_mode = 0;             // SuperDepth3D: Stereoscopic_Mode (0=SBS, 1=TAB)
    int use_2d_plus_depth = 0;             // Preprocessor: Use_2D_Plus_Depth (0 or 1)
};

inline std::string lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

inline bool is_superdepth3d_technique_name(std::string_view name) {
    const std::string low = lower_ascii(name);
    if (low.find("information") != std::string::npos) {
        return false;
    }
    return low.find("meshwarp3d") != std::string::npos ||
           low.find("superdepth3d") != std::string::npos;
}

inline SuperDepth3DParams map_state_to_superdepth3d(const BridgeState &s) {
    SuperDepth3DParams p;
    const std::string low_out = lower_ascii(s.output);
    p.enable_technique = s.stream_active && s.enabled && low_out != "off";

    // Vibepollo separation is normalized screen fraction [0.005..0.080] (default 0.035).
    // SuperDepth3D Depth_Adjustment is percentage [0..100] (default 50).
    p.depth_adjustment =
        std::clamp(s.separation * (50.0f / 0.035f), 0.0f, 100.0f);

    // Vibepollo convergence is [0..1] (default 0.50).
    // SuperDepth3D Zero_Parallax_Distance defaults around 0.025 (max 0.250).
    p.zero_parallax_distance =
        std::clamp(s.convergence * 0.050f, 0.0f, 0.250f);

    p.depth_map = s.depth_invert ? 1 : 0;
    p.depth_map_view = s.depth_debug ? 1 : 0;
    p.eye_swap = s.eye_swap;
    p.stereoscopic_mode = (low_out == "tab") ? 1 : 0;
    p.use_2d_plus_depth = (low_out == "rgbd") ? 1 : 0;
    return p;
}

namespace detail {

inline bool skip_ws(std::string_view s, std::size_t &pos) {
    while (pos < s.size() &&
           std::isspace(static_cast<unsigned char>(s[pos]))) {
        ++pos;
    }
    return pos < s.size();
}

inline bool find_json_value_start(std::string_view json, std::string_view key,
                                  std::size_t &val_pos) {
    const std::string needle = "\"" + std::string(key) + "\"";
    std::size_t idx = 0;
    while ((idx = json.find(needle, idx)) != std::string_view::npos) {
        std::size_t p = idx + needle.size();
        if (!skip_ws(json, p)) {
            return false;
        }
        if (json[p] == ':') {
            ++p;
            if (!skip_ws(json, p)) {
                return false;
            }
            val_pos = p;
            return true;
        }
        idx = p;
    }
    return false;
}

inline bool extract_bool(std::string_view json, std::string_view key, bool &out) {
    std::size_t p = 0;
    if (!find_json_value_start(json, key, p)) {
        return false;
    }
    if (json.compare(p, 4, "true") == 0) {
        out = true;
        return true;
    }
    if (json.compare(p, 5, "false") == 0) {
        out = false;
        return true;
    }
    return false;
}

inline bool extract_string(std::string_view json, std::string_view key,
                           std::string &out) {
    std::size_t p = 0;
    if (!find_json_value_start(json, key, p) || json[p] != '"') {
        return false;
    }
    ++p;
    std::string val;
    while (p < json.size() && json[p] != '"') {
        if (json[p] == '\\' && p + 1 < json.size()) {
            ++p;
        }
        val.push_back(json[p++]);
    }
    if (p >= json.size()) {
        return false;
    }
    out = std::move(val);
    return true;
}

inline bool extract_double(std::string_view json, std::string_view key,
                           double &out) {
    std::size_t p = 0;
    if (!find_json_value_start(json, key, p)) {
        return false;
    }
    std::string num_str;
    while (p < json.size()) {
        const char ch = json[p];
        if ((ch >= '0' && ch <= '9') || ch == '-' || ch == '+' ||
            ch == '.' || ch == 'e' || ch == 'E') {
            num_str.push_back(ch);
            ++p;
        } else {
            break;
        }
    }
    if (num_str.empty()) {
        return false;
    }
    char *end = nullptr;
    const double val = std::strtod(num_str.c_str(), &end);
    if (end == num_str.c_str() || !std::isfinite(val)) {
        return false;
    }
    out = val;
    return true;
}

}  // namespace detail

inline bool parse_bridge_state_line(std::string_view line, BridgeState &out) {
    if (line.empty() || line.front() != '{') {
        return false;
    }
    std::string type;
    if (detail::extract_string(line, "type", type) && type != "state") {
        return false;
    }

    BridgeState parsed = out;
    double d = 0.0;
    if (detail::extract_double(line, "generation", d) && d >= 0.0) {
        parsed.generation = static_cast<std::uint64_t>(d);
    }
    detail::extract_bool(line, "stream_active", parsed.stream_active);
    detail::extract_bool(line, "enabled", parsed.enabled);
    if (detail::extract_double(line, "mode", d)) {
        parsed.mode = std::clamp(static_cast<int>(std::lround(d)), 0, 5);
    }
    detail::extract_string(line, "output", parsed.output);
    if (detail::extract_double(line, "separation", d)) {
        parsed.separation = std::clamp(static_cast<float>(d), 0.005f, 0.080f);
    }
    if (detail::extract_double(line, "convergence", d)) {
        parsed.convergence = std::clamp(static_cast<float>(d), 0.0f, 1.0f);
    }
    detail::extract_bool(line, "hud_flatten", parsed.hud_flatten);
    if (detail::extract_double(line, "hud_strength", d)) {
        parsed.hud_strength = std::clamp(static_cast<float>(d), 0.0f, 1.0f);
    }
    detail::extract_bool(line, "depth_invert", parsed.depth_invert);
    detail::extract_bool(line, "depth_debug", parsed.depth_debug);
    detail::extract_bool(line, "eye_swap", parsed.eye_swap);
    if (detail::extract_double(line, "depth_fps", d)) {
        parsed.depth_fps = std::clamp(static_cast<int>(std::lround(d)), 0, 120);
    }
    if (detail::extract_double(line, "render_scale", d)) {
        parsed.render_scale = std::clamp(static_cast<int>(std::lround(d)), 1, 3);
    }
    if (detail::extract_double(line, "stream_width", d)) {
        parsed.stream_width = std::max(0, static_cast<int>(std::lround(d)));
    }
    if (detail::extract_double(line, "stream_height", d)) {
        parsed.stream_height = std::max(0, static_cast<int>(std::lround(d)));
    }

    out = std::move(parsed);
    return true;
}

}  // namespace reshade_vibepollo
