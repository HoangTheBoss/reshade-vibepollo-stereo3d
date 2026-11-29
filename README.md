# reshade-vibepollo-stereo3d

ReShade Add-on (`vibepollo_stereo3d.addon64`) and bridge tools connecting **Vibepollo-Stereo3D**'s unified 3D control hub to **ReShade SuperDepth3D** (`SuperDepth3D.fx`) on Windows and Linux Proton/Wine games.

## What It Does

- Connects automatically to Vibepollo's loopback NDJSON bridge (`127.0.0.1:47995`, or `$SUNSHINE_STEREO3D_BRIDGE_PORT`).
- Auto-switches `SuperDepth3D.fx` (`MeshWarp3D` / `SuperDepth3D`) per streaming client without manual hotkey/ini edits:
  - **`output = "rgbd"`** (3DS `RGB+D 3D` with `Native Half` / `Native Full`) → sets `Use_2D_Plus_Depth = 1` and enables SuperDepth3D.
  - **`output = "sbs"`** (3DS `Stereo SBS`, Quest/Pico SBS, Xreal/Rokid glasses) → sets `Use_2D_Plus_Depth = 0`, `Stereoscopic_Mode = 0` (Side by Side), and enables SuperDepth3D.
  - **`output = "tab"`** (Top-and-Bottom displays) → sets `Use_2D_Plus_Depth = 0`, `Stereoscopic_Mode = 1` (Top and Bottom), and enables SuperDepth3D.
  - **Stream ends / 2D client (`stream_active = false` or `output = "off"`)** → disables SuperDepth3D automatically.
- Live-updates `SuperDepth3D.fx` uniforms on `reshade_begin_effects` whenever a client (3DS `SELECT → 3D`, XR/VR menu, or Vibepollo Web UI `/api/stereo3d/state`) changes parameters:
  - `separation` → `Depth_Adjustment` (`0..100%`)
  - `convergence` → `Zero_Parallax_Distance` (`0..0.250`)
  - `depth_invert` → `Depth_Map` (`0` normal / `1` reversed)
  - `depth_debug` → `Depth_Map_View` (`0` off / `1` stereo depth view)
  - `eye_swap` → `Eye_Swap`

## Building & Testing

### Native Protocol Unit Tests (Linux or Windows)

```bash
cmake -B build
cmake --build build
ctest --test-dir build --output-on-failure -V
```

### Building `vibepollo_stereo3d.addon64` (Windows DLL / Proton / Wine)

Either build natively on Windows (MSVC/MinGW) with `-DRESHADE_VIBEPOLLO_BUILD_ADDON=ON`, or cross-compile on Linux using the included helper (requires `x86_64-w64-mingw32-g++` or `podman`/`docker`):

```bash
./build-mingw.sh
```

Copy `vibepollo_stereo3d.addon64` next to your game's ReShade `dxgi.dll`/`d3d11.dll` (using ReShade's **with full add-on support** build for single-player / Proton games that allow add-ons).

## License

Add-on and protocol code is MIT licensed ([LICENSE](LICENSE)). Bundled official ReShade SDK headers under `third_party/reshade/` are BSD-3-Clause ([third_party/reshade/RESHADE_LICENSE.md](third_party/reshade/RESHADE_LICENSE.md)).
