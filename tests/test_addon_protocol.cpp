#include "stereo3d_bridge_protocol.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <string>

using namespace reshade_vibepollo;

static bool nearly_equal(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

int main() {
    // 1. Default state parses and maps to default SuperDepth3D values cleanly.
    {
        BridgeState st;
        const std::string line =
            R"({"type":"state","generation":7,"stream_active":true,"enabled":true,"mode":5,"output":"sbs","separation":0.035,"convergence":0.50,"hud_flatten":true,"hud_strength":0.85,"depth_invert":false,"depth_debug":false,"eye_swap":false,"depth_fps":30,"render_scale":2,"stream_width":800,"stream_height":240})";
        assert(parse_bridge_state_line(line, st));
        assert(st.generation == 7);
        assert(st.stream_active);
        assert(st.enabled);
        assert(st.mode == 5);
        assert(st.output == "sbs");
        assert(nearly_equal(st.separation, 0.035f));
        assert(nearly_equal(st.convergence, 0.50f));

        const SuperDepth3DParams p = map_state_to_superdepth3d(st);
        assert(p.enable_technique);
        assert(nearly_equal(p.depth_adjustment, 50.0f));
        assert(nearly_equal(p.zero_parallax_distance, 0.025f));
        assert(p.depth_map == 0);
        assert(p.depth_map_view == 0);
        assert(!p.eye_swap);
        assert(p.stereoscopic_mode == 0);
        assert(p.use_2d_plus_depth == 0);
    }

    // 2. RGB+D, TOP/TAB, invert, debug, eye_swap, and out-of-range clamping.
    {
        BridgeState st;
        const std::string rgbd_line =
            R"({"type":"state","generation":12,"stream_active":true,"enabled":true,"mode":0,"output":"rgbd","separation":0.070,"convergence":1.0,"depth_invert":true,"depth_debug":true,"eye_swap":true})";
        assert(parse_bridge_state_line(rgbd_line, st));
        const SuperDepth3DParams p = map_state_to_superdepth3d(st);
        assert(p.enable_technique);
        assert(nearly_equal(p.depth_adjustment, 100.0f));
        assert(nearly_equal(p.zero_parallax_distance, 0.050f));
        assert(p.depth_map == 1);
        assert(p.depth_map_view == 1);
        assert(p.eye_swap);
        assert(p.stereoscopic_mode == 0);
        assert(p.use_2d_plus_depth == 1);

        BridgeState tab_st;
        const std::string tab_line =
            R"({"type":"state","stream_active":true,"enabled":true,"output":"tab","separation":0.5,"convergence":-1.0})";
        assert(parse_bridge_state_line(tab_line, tab_st));
        assert(nearly_equal(tab_st.separation, 0.080f));
        assert(nearly_equal(tab_st.convergence, 0.0f));
        const SuperDepth3DParams tp = map_state_to_superdepth3d(tab_st);
        assert(tp.stereoscopic_mode == 1);
        assert(tp.use_2d_plus_depth == 0);
        assert(nearly_equal(tp.depth_adjustment, 100.0f));
        assert(nearly_equal(tp.zero_parallax_distance, 0.0f));
    }

    // 3. Inactive or disabled output disables technique.
    {
        BridgeState st;
        assert(parse_bridge_state_line(
            R"({"type":"state","stream_active":false,"enabled":true,"output":"sbs"})",
            st));
        assert(!map_state_to_superdepth3d(st).enable_technique);

        assert(parse_bridge_state_line(
            R"({"type":"state","stream_active":true,"enabled":false,"output":"sbs"})",
            st));
        assert(!map_state_to_superdepth3d(st).enable_technique);

        assert(parse_bridge_state_line(
            R"({"type":"state","stream_active":true,"enabled":true,"output":"off"})",
            st));
        assert(!map_state_to_superdepth3d(st).enable_technique);
    }

    // 4. Non-state lines and malformed JSON are ignored safely.
    {
        BridgeState st;
        st.generation = 42;
        assert(!parse_bridge_state_line(R"({"type":"ack","ok":true})", st));
        assert(!parse_bridge_state_line("not json", st));
        assert(st.generation == 42);
    }

    // 5. Technique name matcher includes MeshWarp3D / SuperDepth3D and skips Information_MW3D.
    {
        assert(is_superdepth3d_technique_name("MeshWarp3D"));
        assert(is_superdepth3d_technique_name("SuperDepth3D"));
        assert(is_superdepth3d_technique_name("SuperDepth3D_VR"));
        assert(!is_superdepth3d_technique_name("Information_MW3D"));
        assert(!is_superdepth3d_technique_name("SMAA"));
    }

    std::cout << "All reshade_vibepollo_stereo3d protocol tests passed.\n";
    return 0;
}
