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
    Mesh.hpp          # Mesh class: static load() via Assimp, draw(), AABB bounds, move-only
    Player.hpp        # Player: WASD+jump+gravity+collision, eyePosition(), update(const SceneObject&)
    Texture.hpp       # Texture class: static load() via stb_image, isValid(), move-only RAII
    Camera.hpp        # Camera: azimuth/elevation, mouse look update(), lookDir(), resetMouse()
    RenderDevice.hpp  # RenderDevice: GL state manager; bindShader/bindTexture (cached), clear, draw
    MeshCache.hpp     # MeshCache: loads each mesh once (.fbx/.obj), returns stable const Mesh& (std::map)
    TextureCache.hpp  # TextureCache: loads each texture path once, returns stable const Texture& (std::map)
    SceneObject.hpp   # SceneObject: meshPath, texPath + non-owning Mesh*/Texture* + TRS + transform; rebuildTransform(), worldAABB()
    SceneEditor.hpp   # SceneEditor: draw(vector<SceneObject>&, TextureCache&, exeDir) renders Tab UI per object; renderObj_() private method
    Dialogs.hpp       # SaveDialog, LoadDialog, AddDialog, SpawnDialog — each owns state + open()/draw(); convention: draw() returns bool on confirm
    SceneUI.hpp       # SceneUI: orchestrates FPS overlay + Scene window; owns editor_ + all dialogs + Clipboard; 160 lines
    SceneSerializer.hpp # SceneSerializer: save/load vector<SceneObject> to/from INI-style scene.txt
    stb_image.cpp     # STB_IMAGE_IMPLEMENTATION translation unit
  shaders/
    default.vert      # Phong vert: outputs vNormal, vFragPos, vModelPos, vUV (perspective), vUV_Affine (noperspective world-space XZ)
    default.frag      # Point light frag: triplanar OR affine UV (u_UseAffine), normal mapping (u_UseNormalMap), gl_FrontFacing correction, attenuation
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
  - Vertex layout: `vec3 position, vec3 normal, vec2 uv` (stride = 8 floats), attribs 0, 1, 2.

  ### RenderDevice
  - Thin stateful wrapper around raw OpenGL. One instance lives in `main()`.
  - `bindShader(shader)` — skips `glUseProgram` if `shader.id` already active.
  - `bindTexture(tex, unit)` — skips `glActiveTexture + glBindTexture` if same `tex.id` on that unit. Tracks up to 8 units (`boundTextureIDs_[8]`).
  - `setInt/Float/Vec3/Mat3/Mat4` — `glUniform*` forwarded to `boundShaderID_` via `glGetUniformLocation`.
  - `clear(r,g,b,a)`, `setViewport`, `setDepthTest`, `setPolygonMode` wrap the equivalent GL calls.
  - `drawMesh(mesh)` — calls `mesh.draw()`.
  - `drawMeshInstanced(mesh, count)` — `glBindVertexArray` + `glDrawElementsInstanced`.
  - Does NOT own any GL objects — purely state-tracks existing ones.

  ### Texture
  - Move-only RAII. `static Texture::load(path)` via stb_image (y-flip on).
  - `isValid()` checks `id != 0`. Binding is handled exclusively by `RenderDevice::bindTexture()`.

  ### TextureCache
  - Exact same pattern as `MeshCache`: `std::map<string, Texture>`, returns stable `const Texture&`, deduplicates by path. `std::map` used so insertions never invalidate existing references.
  - `get(path, wrap = Repeat)` — loads on first call, returns cached reference on subsequent calls.
  - All SceneObject texture pointers source from the same cache — `bricks_color.jpg` is uploaded to the GPU only once.

  ### SceneObject
  - Non-owning `Mesh*` (into `MeshCache`) and non-owning `const Texture*` (into `TextureCache`). Also stores `meshPath` and `texPath` (basenames relative to exe) for serialization.
  - Holds `pos`, `rot` (Euler degrees), `scale`, and composed `glm::mat4 transform`.
  - `rebuildTransform()` composes translate → rotateY → rotateX → rotateZ → scale.
  - No `draw()` method — rendering is exclusively through the instanced path in `main.cpp`. `RenderDevice.hpp` is NOT included here.
  - Copyable (`= default`; shallow copy is safe since all pointers are non-owning). Safe to store in `std::vector<SceneObject>` and snapshot for undo.
  - Adding a new scene prop: construct, set label/mesh/pos, call `rebuildTransform()`, `push_back(std::move(obj))`.

  ### SceneEditor
  - Minimal world-editing UI. `draw(vector<SceneObject>&, TextureCache&, exeDir)` iterates the vector directly.
  - Renders collapsing headers per object with nested Position/Rotation/Scale/Texture tree nodes; uses `PushID/PopID` for unique widget IDs.
  - Calls `obj.rebuildTransform()` whenever any field changes.
  - Called from `SceneUI::draw()`, not directly from `main.cpp`.
  - **Selection**: `selectedIdx_` (public int, -1 = none). Set on any click of a header (`IsItemClicked`). Selected header rendered with `HeaderActive` color tint.
  - **Inline rename**: `editingLabelIdx_` + `labelEditBuf_[128]` + `focusLabelEdit_` flag. Double-clicking a header enters rename mode: `InputText` replaces the header, keyboard focus is set automatically. Enter/click-away commits (via `commitRename_`); Escape cancels. Name clash (checked live via `labelClash_`) turns the field red and blocks commit — user must change the name or press Escape. Delete correctly adjusts both `selectedIdx_` and `editingLabelIdx_`.
  - **Texture swap**: inside the Texture tree node, shows current `texPath` + a scrollable `BeginChild` list of `.jpg`/`.jpeg`/`.png` files in `exeDir`. Clicking any entry immediately updates `obj.texPath` and `obj.tex` via `texCache.get()`.
  - **Undo**: `undoObjects_` + `hasUndo_` (public). Snapshot saved before delete and paste; restored by Ctrl+Z in `SceneUI`.
  - **Group field**: Enter-to-commit staging buffer (`groupEditIdx_`, `groupEditBuf_`). Group header double-click → rename InputText (`editingGroupName_`, `groupNameBuf_`); Enter renames all objects in group.

  ### Dialogs
  - All dialog structs live in `Dialogs.hpp`. Convention: `void open(...)` pre-fills state + calls `ImGui::OpenPopup`, `draw()` returns `bool` true on confirm.
  - `SaveDialog` — filename input, saves via `SceneSerializer::save`.
  - `LoadDialog` — scrollable `.txt` picker + filename input, loads via `SceneSerializer::load`, stores `error` string for caller to display.
  - `AddDialog` — mesh picker (`.fbx`/`.obj`), texture picker, label input; saves undo snapshot before push_back.
  - `SpawnDialog` — DragFloat XYZ + "Use Player Position" shortcut; writes `spawnPos` on confirm.

  ### SceneUI
  - Header-only class (`SceneUI.hpp`, ~160 lines) that orchestrates the ImGui UI. Includes `Dialogs.hpp` and `SceneEditor.hpp`.
  - Owns: `SceneEditor editor_`, `SpawnDialog spawn_`, `SaveDialog save_`, `LoadDialog load_`, `AddDialog add_`, `ImGuiStyle defaultStyle_`, scale index, `Clipboard clipboard_`, `bool clipboardValid_`.
  - `init(const ImGuiStyle&)` — call once after `ImGui::CreateContext()` to capture default style for scale reset.
  - `draw(cursorLocked, useAffineMapping, useNormalMap, noclip, exeDir, meshCache, texCache, platform, objects, playerPos, spawnPos&)` — early-return if cursor locked; renders FPS overlay + Scene window each frame. `spawnPos` is read (for save) and written (by SpawnDialog).
  - **Copy/paste**: `Clipboard` struct holds plain value fields (meshPath, texPath, label, pos, rot, scale, texTile, collidable). Ctrl+C copies selected object; Ctrl+V pastes (saves undo snapshot first); Ctrl+Z restores last undo snapshot.
  - Dialog structs defined in `Dialogs.hpp` — see Dialogs section.

  ### SceneSerializer
  - `save(filePath, platform, objects, spawnPos)` / `load(filePath, meshCache, texCache, platform, objects, spawnPos)` — header-only, no new dependencies.
  - INI-style format: top-level `spawn=x y z`, then `[platform]` section (exactly one), then `[object]` sections. Fields: `label`, `mesh`, `tex`, `pos`, `rot`, `scale`, `tile`, `collidable`, `normalTex`, `group`.
  - Asset paths are basenames; resolved relative to the scene file's directory (= exe dir) on load.
  - Load clears `objects`, overwrites `platform`, and sets `spawnPos`. Missing `spawn=` or `[platform]` leaves those params unchanged (backward-compatible with old files).
  - Returns `bool` — `false` if file not found; caller checks `mesh->vao == 0` per object to detect missing FBX.

  ### Camera
  - `Camera` owns: `azimuth`, `elevation`, `mouseSens` (public), and private `locked_`/`firstMouse_`/`lastX_`/`lastY_`.
  - **Event-driven** — driven by a GLFW cursor pos callback, NOT polling. Accumulates every raw delta during `glfwPollEvents()`.
  - `onCursorPos(double x, double y)` — called by the cursor pos callback; ignores events when unlocked; guards the first event after lock to avoid a jump.
  - `setLocked(bool)` — syncs the locked state; automatically resets the first-mouse guard when locking.
  - `lookDir()` — returns the `glm::vec3` view direction from azimuth + elevation.
  - `WinCtx` struct in `main.cpp` holds `AppState*` + `Camera*` and is stored via `glfwSetWindowUserPointer`, allowing both the framebuffer and cursor pos callbacks to reach game state.
  - Cursor pos callback is registered **before** `ImGui_ImplGlfw_InitForOpenGL` so ImGui auto-chains it — our callback fires first, then ImGui's.

  ### Player
  - Collision: **axis-separated** horizontal AABB — tests `testX` (move only X, keep old Z) and `testZ` (move only Z, keep old X) independently. Blocked axis reverts; unblocked axis slides. Enables wall-sliding without stopping dead.
  - `blockedBy[]` vector (one bool per object): objects that triggered horizontal collision are excluded from the landing check that same frame, preventing snap-up/fall oscillation when standing against a wall.
  - Landing: checks feet Y against `platformTopY` / object top within XZ footprint, skipping any `blockedBy[i]` objects.
  - Respawn: falls below `FALL_LIMIT = -20.0f` → teleport to `spawnPos_`.
  - `eyePosition()` = `position + (0, 1.6, 0)`.
  - `dt` is clamped to `0.05f` (20 fps floor) in `main.cpp` before passing to `player.update()` to prevent physics spikes on slow frames (e.g. first-frame asset loads).
  - **Noclip** (`bool noclip` param, default false): skips all collision/gravity/jump. WASD moves horizontally, E ascends, Q descends. `verticalVelocity` zeroed each frame so re-enabling normal mode doesn't cause a sudden drop. Toggled via "Noclip (Q/E up/down)" checkbox in Scene panel; stored in `AppState::noclip`.

  ### Lighting
  - Point light at `player.eyePosition()` each frame via `u_LightPos` uniform.
  - Fragment normal uses interpolated `vNormal` (computed in vertex shader as `i_NormalMat * aNormal`). The normal matrix is computed CPU-side once per object as `mat3(transpose(inverse(transform)))` and uploaded as a per-instance vertex attrib.
    - Previously used `dFdx`/`dFdy` on `vFragPos` for normals, but this caused black shimmer at triangle edges (GPU 2×2 quads straddle boundaries → garbage derivatives).
  - Normal orientation: `geomN = normalize(vNormal) * (gl_FrontFacing ? 1.0 : -1.0)` — corrects for FBX winding without backface culling. Old upward-flip hack removed.

  ### Instanced rendering
  - All scene objects (platform + `objects` vector) are rendered in one grouped pass — one `glDrawElementsInstanced` per unique (mesh, texture) pair.
  - `InstanceData` struct (104 bytes, verified by `static_assert`): `float model[16]` + `float normalMat[9]` + `float tileSize`.
  - Instance attrib layout (divisor=1, set up once per VAO via `setupInstanceAttribs`):
    - Attribs 3–6: `mat4 i_Model` (64 bytes, 4 × vec4)
    - Attribs 7–9: `mat3 i_NormalMat` (36 bytes, 3 × vec3 at 12-byte stride within struct, offset 64)
    - Attrib 10: `float i_TileSize` (4 bytes, offset 100)
  - `instancedVAOs` (`unordered_set<GLuint>`) tracks which VAOs have been augmented; `setupInstanceAttribs` is called lazily on first draw.
  - `instanceVBO` is a single shared `GL_DYNAMIC_DRAW` buffer re-uploaded each group; one VBO is enough since groups are drawn sequentially.
  - Normal matrix computed CPU-side: `glm::mat3(glm::transpose(glm::inverse(o->transform)))`, packed with `memcpy` into `normalMat[9]`.
  - Vertex shader reads `i_Model`, `i_NormalMat`, `i_TileSize` as per-instance inputs; passes `vNormalMat` (mat3) and `vTileSize` (float) to fragment shader as varyings.

  ### Texture mapping modes (u_UseAffine)
  - Toggled via **"Retro Texture Warp"** checkbox in the ImGui Scene panel (Tab to open).
  - `u_UseAffine = false` (default): **object-space triplanar** — projects from all 3 model-space axes using `vModelPos`; blend weights derived from model-space geometric normal (`normalize(cross(dFdx(vModelPos), dFdy(vModelPos)))`). Both UVs and blend weights are in model space, so the texture is locked to the mesh and projects correctly on any face orientation regardless of world rotation.
  - `u_UseAffine = true`: **world-space XZ affine** — `vUV_Affine` is set to `vec2(vFragPos.x, vFragPos.z)` in the vertex shader (world-space XZ, not mesh UVs), interpolated without perspective correction (`noperspective`). The fragment shader samples with `fract(vUV_Affine * uTileSize)`. This gives a flat top-down projection with affine rasterization warp artifacts (not classic PS1 mesh-UV warping).
  - Both branches are resolved in the fragment shader only; `vUV_Affine` is always emitted by the vertex shader.

  ### Normal mapping (u_UseNormalMap)
  - Toggled via **"Normal Mapping"** checkbox in the ImGui Scene panel. On by default.
  - Only active in triplanar mode (no normal mapping in affine/retro mode).
  - **Triplanar normal mapping** — no per-vertex tangents needed. Each projection axis defines its own analytical TBN:
    - X-proj (UV=`.yz`): T=+Y, B=+Z, N=±X → model-space = `(b·sign, r, g)`
    - Y-proj (UV=`.xz`): T=+X, B=+Z, N=±Y → model-space = `(r, b·sign, g)`
    - Z-proj (UV=`.xy`): T=+X, B=+Y, N=±Z → model-space = `(r, g, b·sign)`
  - `sign(mN.x/y/z)` from `cross(dFdx(vModelPos), dFdy(vModelPos))` determines which face side we're on; `mN` is used for both blend weights (`abs`) and signs.
  - After transforming blended model-space normal to world space via normal matrix, hemisphere-check against `geomN` corrects any sign errors from `mN`.
  - **Known issue / IN PROGRESS**: normal mapping on the ground still needs verification after `gl_FrontFacing` fix. The sign determination via `mN` may still be inconsistent on some geometry. If problems persist, consider passing model-space vertex normal as a separate varying (`vModelNormal = aNormal` in vert shader) to replace `mN` for sign determination.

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

  ### ImGui UI layout (Tab to open)
  - **FPS overlay** — frameless semi-transparent window pinned top-left (10,10); always visible when cursor is unlocked; `NoInputs` so it never intercepts clicks.
  - **Scene window** — `AlwaysAutoResize`; sections top-to-bottom:
    1. UI Scale toggle button
    2. Separator → Retro Texture Warp + Normal Mapping + Noclip (Q/E up/down) checkboxes
    3. Separator + "Scene" label + Separator → Save Scene / Load Scene buttons + red error text if last load failed
    4. Set Spawn button
    5. Add Object button
    5. Separator → per-object collapsing headers (SceneEditor)
  - **Save dialog** (`BeginPopupModal`) — text input for filename (no `.txt`), preview line, Save/Cancel.
  - **Load dialog** — scrollable list of `.txt` files in exe dir (click to select), text input, Load/Cancel. On load failure shows red text: file-not-found or list of FBX basenames with `vao == 0`.
  - **Add Object dialog** — scrollable mesh picker (`.fbx`/`.obj`) + scrollable texture picker (`.jpg`/`.jpeg`/`.png`; defaults to `bricks_color.jpg` if none selected) + label input (auto-filled from mesh stem). Add disabled until mesh selected. New object spawns at `player.position`, `rot=(90,0,0)`, `scale=(1,1,1)`. Duplicate labels get ` 2`, ` 3` suffix.

  ### Controls
  | Key | Action |
  |-----|--------|
  | WASD | Move |
  | Space | Jump |
  | Mouse | Look (FPS) |
  | Tab | Toggle cursor lock / show ImGui Scene panel |
  | F1 | Wireframe debug mode (also prints pos/collision/grounded 1×/sec) |
  | Q/E | Descend/Ascend (noclip mode only) |
  | Escape | Quit |

  ## Planned features
  - ~~**Save/load scene**~~: implemented — `SceneSerializer.hpp`, INI-style `.txt` next to the exe. Saves spawn point, ground platform state, and all scene objects. Load restores all three and teleports player to spawn. Missing FBX reported as red error text in Scene panel.
  - ~~**Add Object in-editor**~~: implemented — "Add Object" button opens FBX picker popup; spawns at player position with auto-numbered label if duplicate.
  - ~~**Instanced rendering**~~: implemented — groups by (mesh, texture) pair, one `glDrawElementsInstanced` per group. `InstanceData` struct with model mat4 + normal mat3 + tileSize; per-instance attribs 3–10; lazy VAO augmentation.
  - ~~**OBJ support**~~: enabled (`ASSIMP_BUILD_OBJ_IMPORTER ON`). OBJ meshes load and render fine; triplanar bricks texture applied by default (MTL ignored). `modular_terrain_collection/` contains 100+ beach/cave terrain OBJs with `Materials_Modular_Terrain.mtl` — 35 flat-color Kd-only materials, no texture maps.
  - **Vertex color / MTL diffuse fallback** *(planned)*: Add `u_UseVertexColor` bool uniform + `u_DiffuseColor` vec3. Fragment shader skips texture sample and uses the flat color instead. Read `aiMaterial::COLOR_DIFFUSE` (`Kd`) per submesh on OBJ load; expose as `diffuseColor` field on `SceneObject`. Enables rapid low-poly prototyping with the modular terrain palette.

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
