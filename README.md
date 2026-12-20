# immersive

> Recovery snapshot. The calibration UI under `apps/calib_ui` was restored from the local source archive dated 2026-03-30 because that directory on the SD card could not be read. Changes to that directory after the archive date may be missing. The other included project files came from the readable working directory.

## calibration_ir - Phase 4 (Live Video) + Phase 5 (Manual Editors)

This repository is a *real, buildable* implementation up to:

- Phase 1: Project IO + Qt project manager
- Phase 2: Warp-only mesh runtime
- Phase 3: Blend mask + blend gamma + brightness + enable/disable + black lift
- **Phase 4: Live video input (GStreamer -> appsink -> RGBA -> GL upload)**
- **Phase 5 (baseline): Manual mesh editor + blend-mask generator inside Qt5 (calib_ui)**
- **Phase 7: Vulkan dmabuf NV12 path (experimental) + dmabuf lifetime hold + DRM modifier parsing (best-effort)**
- **Phase 8: Multi-output / Multi-projector runtime (one window per channel) + output binding UI (screen index/fullscreen)**
- **Phase 9: Runtime output layout persistence (save to project) + per-channel enable in outputs UI**
- **Phase 10: Per-channel video input URI (`video_input.uri_or_path`) for true multi-camera warp+blend**

## Dependencies (Jetson / Ubuntu 22.04)
```bash
sudo apt update
sudo apt install -y build-essential cmake ninja-build git pkg-config \
  qtbase5-dev qtbase5-dev-tools \
  libopencv-dev \
  libegl1-mesa-dev libgles2-mesa-dev \
  libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
  gstreamer1.0-tools gstreamer1.0-plugins-base gstreamer1.0-plugins-good \
  gstreamer1.0-plugins-bad gstreamer1.0-plugins-ugly
```

Jetson-specific plugins (normally present with JetPack):
- `nvv4l2decoder`, `nvvidconv`, `nvarguscamerasrc`

The optional Vulkan player uses `libvulkan-dev` and `glslang-tools` to build its shaders.

## Build

Run the commands below from the project root.

```bash
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --parallel 3
```

## Run

### calib_ui (Phase 5 baseline)
```bash
./build-release/apps/calib_ui/calib_ui
```

Tabs:
- Project: edit surface/output/grid + blend/black params
- Mesh Editor: drag grid points (pos) + smoothing
- Blend Mask Tool: generate ramp masks (no external tools)

Menu: Tools -> Apply to Runtime
Launches runtime_player with `--watch` so it reloads automatically after Save.

### runtime_player (Phase 4 + Phase 3)
```bash
./build-release/apps/runtime_player/runtime_player --project assets/sample_projects/cylinder_demo.cir --watch
```

Use the **Video Input** dock:
- Choose RTSP / CSI / USB / File / Custom
- Set source type and optional global fallback URI
- Start / Stop (starts one pipeline per enabled channel)
- FPS updates every 0.5s
- Multi Preview composites per-channel live inputs (for real overlap/blend use 2+ active channels, ideally 3)
- The three-USB sample places its channels horizontally in Multi Preview. The `preview_horizontal_overlap` project field sets the fraction shared by adjacent channels in this preview.

Use the **Outputs** tab:
- Set per-channel `Screen Index` / `Fullscreen`
- Set per-channel `Video URI` (for example: `/dev/video0`, `/dev/video1`, `/dev/video2`)
- Save layout to project (`project.cir.json`)

### One USB camera and three virtual outputs

Choose **Start Single USB Demo** in **Outputs**, or run this command from the project root.

```bash
./build-release/apps/runtime_player/runtime_player --single-usb-demo
```

The demo opens `/dev/video0` once at the requested 1280×720 and 30 FPS. Three warp meshes crop the left, center and right of the shared frame. Each virtual output is 480×720, with 80 pixels of overlap between neighbors. The demo starts in **Blend Preview**, which reconstructs the continuous image from all three outputs. **Separate Outputs** displays the full crops side by side for inspection. Use the **Blend mask** overlay or the individual output windows to inspect the actual edge masks. **Stop** releases the camera.

## Runtime Bundle Export
Export a deployable bundle containing config + runtime assets (mesh/masks/gain/LUT).
- In `calib_ui`: `File -> Export Runtime Bundle...`
- Output layout is a standard `.cir` folder (bundle root contains `project.cir.json` and `channels/...` assets).

```bash
python3 scripts/finalize_and_run.py /path/to/YourProject.cir
```

Logs (with rotation) are written to `logs/runtime_player.log` and `logs/vk_runtime_player.log` under the project or bundle folder.

## Phase 4 Notes (Performance)
Current implementation is **Step 1**:
- Decode/convert to RGBA in GStreamer
- appsink delivers CPU RGBA
- runtime uploads RGBA to GL texture each frame

Next optimization (Step 2):
- DMABUF / EGLImage import to avoid CPU copies (not yet enabled in this phase).

## Tests
Standard tests:
```bash
ctest --test-dir build-release --output-on-failure
```

Performance smoke test (skips unless env vars are set):
```bash
export CIR_PERF_PIPELINE='videotestsrc is-live=true pattern=smpte ! videoconvert ! video/x-raw,format=RGBA,width=1280,height=720,framerate=30/1 ! appsink name=sink'
export CIR_PERF_FPS_MIN=29.5
export CIR_PERF_SECONDS=3
ctest --test-dir build-release -R cir_test_perf_fps --output-on-failure
```

Three-projector Warp and Blend validation on a desktop with OpenGL ES 3.0 and the GStreamer PNG decoder:

```bash
CIR_WARP_BLEND_OUTPUT="$PWD/build-release/warp-blend-validation" \
  ctest --test-dir build-release -R '^cir_test_three_projector$' -V
```

The test writes three input images, their warped outputs, the reference canvas and both blend results. It then measures three simultaneous 1080p video inputs through the same renderer.
