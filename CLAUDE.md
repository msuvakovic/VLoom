# VLoom — Project Memory

## What this is
A first-person OpenGL 3.3 renderer/game called **VLoom**. The player walks on a floating island, can jump, and is lit by a point light that follows them. Built incrementally: cube → textured ground → FBX loading → FPS controller → modular refactor.

## Build
```bash
cmake -B build && cmake --build build -j$(nproc)
NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia ./build/cube_renderer
```
Assets and shaders are copied to the build dir by CMake (`configure_file ... COPYONLY`). Re-run CMake after adding new assets.

## File structure
```
src/
  main.cpp          # Window/GL init, GLFW callbacks, ImGui, main loop; exeDir()/exePath() helpers
  Shader.hpp        # Shader class: fromFiles(), move-only RAII
  Mesh.hpp          # Mesh class: static load() via Assimp, draw(), AABB bounds, defaultDiffuse, move-only
  Player.hpp        # Player: WASD+jump+gravity+collision, noclip, eyePosition(), update()
  Texture.hpp       # Texture class: static load() via stb_image, isValid(), move-only RAII
  Camera.hpp        # Camera: azimuth/elevation, mouse look onCursorPos(), lookDir(), setLocked()
  RenderDevice.hpp  # RenderDevice: GL state manager; bindShader/bindTexture (cached), drawInstanced, owns instanceVBO_
  MeshCache.hpp     # MeshCache: loads each mesh once (.fbx/.obj), returns stable const Mesh& (std::map)
  TextureCache.hpp  # TextureCache: loads each texture path once, returns stable const Texture& (std::map)
  InstanceData.hpp  # InstanceData: 120-byte per-instance GPU struct (model mat4 + normalMat mat3 + tileSize + diffuseColor + useVertexColor)
  SceneObject.hpp   # SceneObject: meshPath/texPath/normalTexPath + non-owning Mesh*/Texture* + TRS + diffuseColor/useVertexColor + groupName; rebuildTransform(), worldAABB()
  SceneEditor.hpp   # SceneEditor: draw(platform, objects, texCache, exeDir); per-object collapsing UI with rename, flat color, texture/normal swap, group, collidable, undo, delete
  Dialogs.hpp       # SaveDialog, LoadDialog, AddDialog, SpawnDialog — each owns state + open()/draw()
  SceneUI.hpp       # SceneUI: main menu bar (File/Edit/Add/View) + FPS overlay + Scene window; ~268 lines
  EditorWidgets.hpp # fileListItems(): shared ImGui file picker (Selectable per file matching extensions)
  SceneSerializer.hpp # SceneSerializer: save/load vector<SceneObject> to/from INI-style scene.txt
  stb_image.cpp     # STB_IMAGE_IMPLEMENTATION translation unit
shaders/
  default.vert      # Phong vert: outputs vNormal, vFragPos, vModelPos, vUV, vUV_Affine, vDiffuseColor, vUseVertexColor
  default.frag      # Point light frag: triplanar OR affine UV, normal mapping, flat color override, gl_FrontFacing correction
assets/
  Pieces/           # 79 binary FBX pieces (see Asset library section for full list)
  Textures/
    Bricks076A_1K-JPG (2)/
      Bricks076A_1K-JPG_Color.jpg        # → copied to build as bricks_color.jpg (active)
      Bricks076A_1K-JPG_AmbientOcclusion.jpg
      Bricks076A_1K-JPG_Displacement.jpg
      Bricks076A_1K-JPG_NormalGL.jpg     # → copied to build as bricks_normal.jpg (active, bound on unit 1)
      Bricks076A_1K-JPG_NormalDX.jpg
      Bricks076A_1K-JPG_Roughness.jpg
    texture.png       # Generic texture at assets root (unused in code)
    Sample 1-5/       # Sample scene FBX files (one per subfolder)
modular_terrain_collection/  # 100+ beach/cave terrain OBJs + MTLs (flat Kd colors); untracked
CMakeLists.txt
toolchain-mingw.cmake
```

## Dependencies (all via FetchContent)
| Lib | Version | Notes |
|-----|---------|-------|
| GLFW | 3.4 | X11 only, Wayland off |
| GLM | 1.0.1 | math |
| GLAD | v0.1.36 | GL 3.3 core |
| Assimp | v5.3.1 | FBX + OBJ importers (`ASSIMP_BUILD_FBX_IMPORTER ON`, `ASSIMP_BUILD_OBJ_IMPORTER ON`) |
| ImGui | v1.91.8 | FetchContent_Populate (no CMakeLists), sources added via target_sources |
| stb | master | header-only, stb_image.cpp provides the implementation TU |

## Key architecture decisions

### Shader
- Source-string constructor + `static Shader::fromFiles(vertPath, fragPath)`
- `readFile()` uses `std::ifstream` + `rdbuf()`; prints error and returns `""` if file missing

### Mesh
- Move-only (no copy). `static Mesh::load(path)` factory.
- Stores `boundsMin`/`boundsMax` in model-local space for AABB collision.
- Stores `defaultDiffuse` — reads `AI_MATKEY_COLOR_DIFFUSE` (`Kd`) from the first Assimp material on load; defaults to white if absent. Used to auto-fill `SceneObject::diffuseColor` in AddDialog.
- Vertex layout: `vec3 position, vec3 normal, vec2 uv` (stride = 8 floats), attribs 0, 1, 2.

### RenderDevice
- Thin stateful wrapper around raw OpenGL. One instance lives in `main()`.
- **Owns** `instanceVBO_` (GLuint, `GL_DYNAMIC_DRAW`) — the single shared buffer re-uploaded each instanced group.
- `bindShader(shader)` — skips `glUseProgram` if `shader.id` already active; clears the uniform location cache on switch.
- `bindTexture(tex, unit)` — skips `glActiveTexture + glBindTexture` if same `tex.id` on that unit. Tracks up to 8 units (`boundTextureIDs_[8]`).
- `setInt/Float/Vec3/Mat3/Mat4` — `glUniform*` forwarded to `boundShaderID_` via cached `glGetUniformLocation`.
- `clear(r,g,b,a)`, `setViewport`, `setDepthTest`, `setPolygonMode` wrap the equivalent GL calls.
- `drawMesh(mesh)` — calls `mesh.draw()` directly (non-instanced fallback).
- `drawInstanced(mesh, instances)` — uploads `instances` to `instanceVBO_`, lazily augments the VAO on first use, fires `glDrawElementsInstanced`.
- Cache invalidation note: external GL state changes will desync the cache. Only use within the controlled main loop.

### Texture
- Move-only RAII. `static Texture::load(path)` via stb_image (y-flip on).
- `isValid()` checks `id != 0`. Binding is handled exclusively by `RenderDevice::bindTexture()`.

### TextureCache
- Same pattern as `MeshCache`: `std::map<string, Texture>`, returns stable `const Texture&`, deduplicates by path. `std::map` used so insertions never invalidate existing references.
- `get(path, wrap = Repeat)` — loads on first call, returns cached reference on subsequent calls.

### SceneObject
- Non-owning `Mesh*` (into `MeshCache`) and non-owning `const Texture*` (into `TextureCache`). Also stores `meshPath` and `texPath` (basenames relative to exe) for serialization.
- Fields: `pos`, `rot` (Euler degrees), `scale`, composed `glm::mat4 transform`, `texTile`, `collidable`, `groupName`.
- `type` (`Type::Mesh` / `Type::PointLight`) + `lightIntensity` (PointLight only; light color reuses `diffuseColor`).
- Flat color: `diffuseColor` (vec3, default white) + `useVertexColor` (bool, default false). When true, the fragment shader skips the texture sample and uses `diffuseColor` directly. Auto-initialized from `mesh->defaultDiffuse` in AddDialog.
- Per-object normal map: `normalTexPath` (basename, empty = use scene default) + non-owning `const Texture* normalTex` (nullptr = use scene default).
- `rebuildTransform()` composes translate → rotateY → rotateX → rotateZ → scale.
- No `draw()` method — rendering is exclusively through the instanced path in `main.cpp`.
- Copyable (`= default`; shallow copy is safe since all pointers are non-owning). Safe to store in `std::vector<SceneObject>` and snapshot for undo.

### SceneEditor
- `draw(SceneObject& platform, vector<SceneObject>& objects, TextureCache&, exeDir)` — renders platform UI first (always visible, no delete), then groups, then ungrouped objects.
- Per-object `renderObj_()` renders collapsing headers with:
  - **Inline rename**: double-click header → `InputText` with live clash detection (red field) and Enter/click-away commit. Escape cancels.
  - **Position/Rotation/Scale** tree nodes with DragFloat widgets.
  - **Texture** tree node: "Flat Color" checkbox + inline `ColorEdit3` when enabled; tile drag; scrollable color texture picker; scrollable normal map picker (with "(default)" option to clear).
  - **Collidable** checkbox.
  - **Group** field: `TextDisabled` display + "Set" button → `InputText` with Enter/Escape handling.
- **Selection**: `selectedIdx_` (public int, -1 = none). Selected header rendered with `HeaderActive` tint.
- **Group rename**: double-click group header → `InputText`; Enter renames all objects in the group.
- **Undo**: `undoObjects_` + `hasUndo_` (public). Snapshot saved before delete; consumed by `SceneUI`.
- **Delete**: `-` SmallButton triggers a `BeginPopupModal` confirm; adjusts `selectedIdx_`, `editingLabelIdx_`, `groupEditIdx_` after erase.

### Dialogs
- All dialog structs live in `Dialogs.hpp`. Convention: `void open(...)` sets a deferred `wantOpen_` flag; `draw()` calls `ImGui::OpenPopup` when the flag is set (so `open()` is safe to call from any ID-stack scope, e.g. the main menu bar) and returns `bool` true on confirm (SpawnDialog) or void (others). All four dialogs use this same deferred pattern.
- `SaveDialog` — filename input, saves via `SceneSerializer::save`.
- `LoadDialog` — scrollable `.txt` picker + filename input, loads via `SceneSerializer::load`, stores `error` string for caller to display.
- `AddDialog` — mesh picker (`.fbx`/`.obj`), texture picker (`.jpg`/`.jpeg`/`.png`; defaults to `bricks_color.jpg`), label input (auto-filled from mesh stem). On add: auto-numbers duplicate labels, sets `obj.diffuseColor = obj.mesh->defaultDiffuse`, spawns at `playerPos` with `rot=(90,0,0)`, saves undo snapshot.
- `SpawnDialog` — DragFloat XYZ + "Use Player Position" shortcut; returns true on confirm.

### SceneUI
- Header-only class (`SceneUI.hpp`, ~268 lines) that orchestrates the full ImGui UI.
- Owns: `SceneEditor editor_`, `SpawnDialog spawn_`, `SaveDialog save_`, `LoadDialog load_`, `AddDialog add_`, `ImGuiStyle defaultStyle_`, `scaleIdx_`, `showFps_`, `Clipboard clipboard_`, `bool clipboardValid_`.
- Public: `glm::vec3 pendingSpawn`; `bool hasPendingSpawn` — set by LoadDialog and SpawnDialog; read+cleared by `main.cpp` each frame.
- `init(const ImGuiStyle&)` — call once after `ImGui::CreateContext()`.
- `draw(cursorLocked, useAffineMapping&, useNormalMap&, noclip&, exeDir, meshCache, texCache, platform, objects, playerPos, spawnPos&)` — early-return if cursor locked.
- **Main menu bar** (always drawn when unlocked):
  - **File**: New Scene (clears objects, saves undo), Save Scene, Load Scene.
  - **Edit**: Undo (Ctrl+Z), Copy (Ctrl+C), Paste (Ctrl+V) with enabled state tied to selection/clipboard; Set Spawn Point… (opens SpawnDialog).
  - **Add**: Object… (opens AddDialog), Point Light (calls `addLight()` helper — spawns a light at the player with a unique label + undo snapshot).
  - **View**: FPS Counter toggle, Retro Texture Warp, Normal Mapping, Noclip, UI Scale submenu (Small/Medium/Large).
- All scene-authoring triggers live in the menu bar; the Scene window is now a pure inspector.
- **FPS overlay** — frameless semi-transparent window pinned below menu bar; toggled via View menu.
- **Scene window** — `AlwaysAutoResize`; contains load error text, the four dialog `draw()` bodies (Save/Load/Add/Spawn popups — invoked every frame so their modals can render), then `SceneEditor`.
- **Copy/paste**: `Clipboard` struct holds `meshPath`, `texPath`, `label`, `groupName`, `pos`, `rot`, `scale`, `diffuseColor`, `texTile`, `collidable`, `useVertexColor`. Ctrl+C/V/Z handled via both menu items and keyboard shortcuts (guarded by `!io.WantTextInput`).

### SceneSerializer
- `save(filePath, platform, objects, spawnPos)` / `load(filePath, meshCache, texCache, platform, objects, spawnPos)` — header-only, no new dependencies.
- INI-style format: top-level `spawn=x y z`, then `[platform]` section (exactly one), then `[object]` sections.
- Fields per section: `label`, `mesh`, `tex`, `pos`, `rot`, `scale`, `tile`, `collidable`, `flatColor`, `diffuse`, `normalTex`, `group`.
- Asset paths are basenames; resolved relative to the scene file's directory (= exe dir) on load.
- Load clears `objects`, overwrites `platform`, and sets `spawnPos`. Missing `spawn=` or `[platform]` leaves those params unchanged (backward-compatible with old files).
- Returns `bool` — `false` if file not found; caller checks `mesh->vao == 0` per object to detect missing FBX.

### Camera
- `Camera` owns: `azimuth`, `elevation`, `mouseSens` (public), and private `locked_`/`firstMouse_`/`lastX_`/`lastY_`.
- **Event-driven** — driven by a GLFW cursor pos callback, NOT polling. Accumulates every raw delta during `glfwPollEvents()`.
- `onCursorPos(double x, double y)` — called by the cursor pos callback; ignores events when unlocked; guards the first event after lock to avoid a jump.
- `setLocked(bool)` — syncs the locked state; automatically resets the first-mouse guard when locking.
- `lookDir()` — returns the `glm::vec3` view direction from azimuth + elevation.
- `WinCtx` struct in `main.cpp` holds `AppState*` + `Camera*` and is stored via `glfwSetWindowUserPointer`.
- Cursor pos callback is registered **before** `ImGui_ImplGlfw_InitForOpenGL` so ImGui auto-chains it — our callback fires first, then ImGui's.

### Player
- Collision: **axis-separated** horizontal AABB — tests `testX` (move only X, keep old Z) and `testZ` (move only Z, keep old X) independently. Blocked axis reverts; unblocked axis slides. Enables wall-sliding without stopping dead.
- `blockedBy[]` vector (one bool per object): objects that triggered horizontal collision are excluded from the landing check that same frame, preventing snap-up/fall oscillation when standing against a wall.
- Landing: checks feet Y against platform top / object top within XZ footprint, skipping any `blockedBy[i]` objects.
- Respawn: falls below `FALL_LIMIT = -20.0f` → teleport to `spawnPos_`.
- `eyePosition()` = `position + (0, 1.6, 0)`.
- `dt` is clamped to `0.05f` (20 fps floor) in `main.cpp` before passing to `player.update()`.
- **Noclip** (`bool noclip` param): skips all collision/gravity/jump. WASD moves horizontally, E ascends, Q descends. `verticalVelocity` zeroed each frame. Toggled via View menu; stored in `AppState::noclip`.

### Lighting
- Up to 16 point lights (`MAX_LIGHTS` in `default.frag`). Index 0 is always the player headlight at `player.eyePosition()` (white). Remaining slots are filled each frame from `objects` with `type == PointLight`.
- Uploaded as `u_LightCount`, `u_LightPos[16]`, `u_LightColor[16]` (pre-multiplied `diffuseColor * lightIntensity`) via `RenderDevice::setVec3Array`.
- Per-light diffuse with attenuation `1 / (1 + 0.14d + 0.07d²)`, summed, plus `0.15 * baseColor` ambient.
- Fragment normal uses interpolated `vNormal` (computed in vertex shader as `i_NormalMat * aNormal`). The normal matrix is computed CPU-side once per object as `mat3(transpose(inverse(transform)))` and uploaded as a per-instance vertex attrib.
- Normal orientation: `geomN = normalize(vNormal) * (gl_FrontFacing ? 1.0 : -1.0)` — corrects for FBX winding without backface culling.

### Instanced rendering
- All scene objects (platform + `objects` vector) are rendered in one grouped pass — one `glDrawElementsInstanced` per unique **(mesh, colorTex, normalTex) triple**.
- Grouping key: `std::tuple<const Mesh*, const Texture*, const Texture*>` — per-object normal map is part of the key, so objects with different normal maps get separate draw calls.
- `InstanceData` struct (**120 bytes**, verified by `static_assert`):
  - `float model[16]` — mat4, offset 0
  - `float normalMat[9]` — mat3, offset 64
  - `float tileSize` — offset 100
  - `float diffuseColor[3]` — vec3, offset 104
  - `float useVertexColor` — 0.0 or 1.0, offset 116
- Instance attrib layout (divisor=1, set up once per VAO via `setupInstanceAttribs_`):
  - Attribs 3–6: `mat4 i_Model` (64 bytes)
  - Attribs 7–9: `mat3 i_NormalMat` (36 bytes, 3 × vec3 at 12-byte stride, offset 64)
  - Attrib 10: `float i_TileSize` (offset 100)
  - Attrib 11: `vec3 i_DiffuseColor` (offset 104)
  - Attrib 12: `float i_UseVertexColor` (offset 116)
- `instancedVAOs_` (`unordered_set<GLuint>`) tracks which VAOs have been augmented; setup is called lazily on first draw.
- `instanceVBO_` is a single shared `GL_DYNAMIC_DRAW` buffer owned by `RenderDevice`, re-uploaded each group.
- Normal matrix computed CPU-side: `glm::mat3(glm::transpose(glm::inverse(o->transform)))`, packed with `memcpy`.

### Flat color / MTL diffuse
- Fully implemented. Per-object `useVertexColor` (bool on `SceneObject`, `float` in `InstanceData`) skips the texture sample in the fragment shader and uses `diffuseColor` instead.
- Fragment shader line: `vec3 baseColor = (vUseVertexColor > 0.5) ? vDiffuseColor : texColor.rgb;`
- On add, `obj.diffuseColor = obj.mesh->defaultDiffuse` auto-loads the `Kd` value from MTL.
- UI: "Flat Color" checkbox in the Texture tree node; inline `ColorEdit3` appears when enabled.
- Serialized as `flatColor=0/1` and `diffuse=r g b` in scene files.

### Texture mapping modes (u_UseAffine)
- Toggled via **View → Retro Texture Warp** in the menu bar.
- `u_UseAffine = false` (default): **object-space triplanar** — projects from all 3 model-space axes using `vModelPos`; blend weights derived from model-space geometric normal (`normalize(cross(dFdx(vModelPos), dFdy(vModelPos)))`). Texture is locked to the mesh regardless of world rotation.
- `u_UseAffine = true`: **world-space XZ affine** — `vUV_Affine = vec2(vFragPos.x, vFragPos.z)` in the vertex shader, interpolated without perspective correction (`noperspective`). Fragment samples with `fract(vUV_Affine * vTileSize)`. Flat top-down projection with affine warp artifacts.
- Both branches resolved in fragment shader only; `vUV_Affine` is always emitted by the vertex shader.

### Normal mapping (u_UseNormalMap)
- Toggled via **View → Normal Mapping**. On by default. Only active in triplanar mode.
- **Triplanar normal mapping** — no per-vertex tangents needed. Each projection axis defines its own analytical TBN:
  - X-proj (UV=`.yz`): T=+Y, B=+Z, N=±X → model-space = `(b·sign, r, g)`
  - Y-proj (UV=`.xz`): T=+X, B=+Z, N=±Y → model-space = `(r, b·sign, g)`
  - Z-proj (UV=`.xy`): T=+X, B=+Y, N=±Z → model-space = `(r, g, b·sign)`
- `sign(mN.x/y/z)` from `cross(dFdx(vModelPos), dFdy(vModelPos))` determines face side; `mN` used for both blend weights (`abs`) and signs.
- After blending and transforming to world space via normal matrix, hemisphere-check against `geomN` corrects any sign errors.
- Per-object normal map: each `SceneObject` has `normalTexPath` + `normalTex*`. The render loop uses the object's own normal map if set, falling back to the scene default `bricks_normal.jpg` (bound on unit 1). Objects with different normal maps are in separate instanced draw groups.

### Asset loading
- All assets resolved relative to the executable via `exePath()`.
  - Linux: reads `/proc/self/exe`
  - Windows: uses `GetModuleFileNameW` (`WIN32_LEAN_AND_MEAN` + `<windows.h>`, guarded by `#ifdef _WIN32`)
- `configure_file(... COPYONLY)` in CMakeLists.txt copies assets to the build dir at configure time.
- Assimp builds as a **static lib** (`libassimp.a`) when cross-compiled with MinGW — baked into the exe, no DLL to ship.
- POST_BUILD `copy_if_different` still present for shared-lib Linux builds where `libassimp.so` is needed.

### Windows distribution
- Cross-compile from Linux: `cmake -B build-win -DCMAKE_TOOLCHAIN_FILE=toolchain-mingw.cmake && cmake --build build-win -j$(nproc)`
- MinGW runtime statically linked (`-static-libgcc -static-libstdc++`) — no `libstdc++` / `libgcc` DLLs needed.
- Release zip (`VLoom-windows.zip`) contains only runtime files: `cube_renderer.exe`, `bricks_color.jpg`, `bricks_normal.jpg`, `*.fbx`, `shaders/`, `THIRD_PARTY_LICENSES.txt`
- Recreate the zip: `cd build-win && zip -r ../VLoom-windows.zip cube_renderer.exe bricks_color.jpg bricks_normal.jpg ground.fbx ramp1.fbx railing.fbx shaders/ ../THIRD_PARTY_LICENSES.txt`

### ImGui UI layout (Tab to unlock cursor)
- **Main menu bar** — always visible when cursor unlocked:
  - **File**: New Scene, Save Scene, Load Scene
  - **Edit**: Undo (Ctrl+Z), Copy (Ctrl+C), Paste (Ctrl+V), Set Spawn Point…
  - **Add**: Object…, Point Light
  - **View**: FPS Counter, Retro Texture Warp, Normal Mapping, Noclip (Q/E up/down), UI Scale (Small/Medium/Large)
- **FPS overlay** — frameless semi-transparent window pinned below menu bar; toggled via View menu.
- **Scene window** — `AlwaysAutoResize`; sections top-to-bottom:
  1. Red error text if last load failed
  2. The four dialog `draw()` bodies (Save/Load/Add/Spawn — no visible widgets until their popup opens)
  3. `SceneEditor` (platform + per-object collapsing headers)
- **Save dialog** (`BeginPopupModal`) — filename input (no `.txt`), preview line, Save/Cancel.
- **Load dialog** — scrollable `.txt` list + filename input, Load/Cancel. On load failure: file-not-found or list of meshes with `vao == 0`.
- **Add Object dialog** — scrollable mesh picker (`.fbx`/`.obj`) + scrollable texture picker + label input. Add disabled until mesh selected. New object: `rot=(90,0,0)`, `scale=(1,1,1)`, diffuse auto-loaded from MTL.
- **Spawn dialog** — DragFloat XYZ + "Use Player Position" shortcut, Set/Cancel.
- **Keyboard shortcuts** (active when `!io.WantTextInput`): Ctrl+C, Ctrl+V, Ctrl+Z.

### Controls
| Key | Action |
|-----|--------|
| WASD | Move |
| Space | Jump |
| Mouse | Look (FPS) |
| Tab | Toggle cursor lock / show ImGui UI |
| F1 | Wireframe debug mode (also prints pos/collision/grounded 1×/sec) |
| Q/E | Descend/Ascend (noclip mode only) |
| Escape | Quit |

## Implemented features
- ~~**Save/load scene**~~: `SceneSerializer.hpp`, INI-style `.txt` next to the exe. Saves spawn, platform, and all scene objects. Load restores all three.
- ~~**Add Object in-editor**~~: "Add Object" button opens FBX picker popup; spawns at player position with auto-numbered label.
- ~~**Instanced rendering**~~: groups by (mesh, colorTex, normalTex) triple, one `glDrawElementsInstanced` per group. 120-byte `InstanceData`; per-instance attribs 3–12; lazy VAO augmentation.
- ~~**OBJ support**~~: `ASSIMP_BUILD_OBJ_IMPORTER ON`. OBJ meshes load and render. `modular_terrain_collection/` contains 100+ beach/cave terrain OBJs with 35 flat-color Kd-only materials.
- ~~**Vertex color / MTL diffuse fallback**~~: `useVertexColor` + `diffuseColor` on `SceneObject`; `Mesh::defaultDiffuse` from `AI_MATKEY_COLOR_DIFFUSE`; "Flat Color" checkbox + color picker in editor; serialized as `flatColor`/`diffuse` in scene files.
- ~~**Per-object normal maps**~~: `normalTexPath`/`normalTex` on `SceneObject`; selectable per-object in editor; normal map is part of the instanced group key; falls back to scene default.
- ~~**Main menu bar**~~: File/Edit/View menus replacing in-window buttons and checkboxes; keyboard shortcuts (Ctrl+C/V/Z) wired through both menu items and direct key handling.
- ~~**N point lights**~~: `SceneObject::Type` enum (`Mesh`, `PointLight`). Lights live in `objects` vector alongside meshes. Player headlight is always index 0; scene lights collected each frame and uploaded as `u_LightPos[16]` / `u_LightColor[16]` (pre-multiplied `color * intensity`) uniform arrays. Fragment shader loops over `u_LightCount`. Editor shows position/color/intensity UI for lights. Serialized as `type=light` sections (no mesh/tex fields). Added via **Add → Point Light** (`SceneUI::addLight()`). Lights excluded from instanced draw list and don't collide.

## Asset library (assets/Pieces/)
Binary FBX files (`Kaydara FBX Binary`). 79 pieces total:
- **Ground**: ground, ground1, ground corner
- **Ramps**: ramp, ramp1
- **Stairs**: stairs, stairs1, stairs2, stairs corner, stairs corner1
- **Walls**: wall, wall1, wall corner, wall corner1, wall corner4, wall corner bottom, wall corner bottom1, wall corner bottom2, wall corner top, wall corner top1, wall door, wall door1, wall door2, wall window, wall window1
- **Doors/Windows**: door, door1, door2, door3, window, window1
- **Railings/Fences**: railing, railing edge, fence, fence2, fence3, fence edge, fence wood
- **Pillars**: pillar, pillar1, pillar2, pillar3, pillar4
- **Primitives**: cube, cube4–9, cylinder, cylinder1–5, sphere, sphere1, sphere2, cone, cone1–4, torus, box
- **Props**: ladder, ladder1, spike, spikes big, spikes small, coin, key, arrow, toggle switch

## Texture library (assets/Textures/)
- **Bricks076A_1K-JPG (2)/**: Full PBR set — Color + NormalGL copied to build as `bricks_color.jpg` / `bricks_normal.jpg` (both active). AO, Displacement, NormalDX, Roughness present in source but not copied.
