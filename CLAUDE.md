# VLoom — Project Memory

## What this is
A first-person OpenGL 3.3 renderer/game called **VLoom**. The player walks on a floating island, can jump, and is lit by a point light that follows them. Built incrementally: cube → textured ground → FBX loading → FPS controller → modular refactor.

## Build
```bash
cmake -B build && cmake --build build -j$(nproc)
NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia ./build/cube_renderer
```
Assets and shaders are copied to the build dir by CMake (`configure_file ... COPYONLY`). Re-run CMake after adding new assets.

**"Window creation failed" on launch** — the NVIDIA dGPU is off. This laptop (ASUS, `supergfxctl`) can be in `Integrated` mode, which removes the NVIDIA GPU from the PCI bus (`nvidia-smi` fails, boot log shows `NVRM: No NVIDIA GPU found`); the `__GLX_VENDOR_LIBRARY_NAME=nvidia` env var then makes GLX context creation fail. Either run `./build/cube_renderer` without the NV env vars (AMD Radeon 880M/890M iGPU handles GL 3.3 fine), or `supergfxctl -m Hybrid` + log out/in. Check with `supergfxctl -g`.

## File structure
```
src/                  # include root: #include "render/Mesh.hpp" etc. (CMake adds ${CMAKE_SOURCE_DIR}/src)
  main.cpp            # Window/GL init, GLFW callbacks, ImGui, main loop; findExeDir() (called once → `exeDir`), exePath(dir, rel)
  render/             # GPU + asset loading — knows nothing about scenes, gameplay, or the editor
    Shader.hpp        # Shader class: fromFiles(), move-only RAII
    Mesh.hpp          # Mesh class: static load() via Assimp, draw(), AABB bounds, defaultDiffuse, CPU tris for picking, move-only
    Texture.hpp       # Texture class: static load() via stb_image, isValid(), move-only RAII
    RenderDevice.hpp  # RenderDevice: GL state manager; bindShader/bindTexture (cached), drawInstanced, owns instanceVBO_
    InstanceData.hpp  # InstanceData: 120-byte per-instance GPU struct (model mat4 + normalMat mat3 + tileSize + diffuseColor + useVertexColor)
    MeshCache.hpp     # MeshCache: loads each mesh once (.fbx/.obj), returns stable const Mesh& (std::map)
    TextureCache.hpp  # TextureCache: loads each texture path once, returns stable const Texture& (std::map)
    stb_image.cpp     # STB_IMAGE_IMPLEMENTATION translation unit
  scene/              # What a level is: plain copyable data + save/load (future: Archetype, ArchetypeCache)
    SceneObject.hpp   # SceneObject: meshPath/texPath/normalTexPath + non-owning Mesh*/Texture* + TRS + diffuseColor/useVertexColor + groupName; rebuildTransform(), worldAABB()
    SceneSerializer.hpp # SceneSerializer: save/load vector<SceneObject> to/from INI-style scene.txt
    Archetype.hpp     # Archetype struct, ArchField bits, copyArchFields() (the one field list), archetypeDefaults(), resolve(), resolveInstancesOf()
    ArchetypeCache.hpp # ArchetypeCache: loads <name>.arch once (std::map, stable refs), recursive parents, cycle cutting, reload(), available(), errors()
    ParseUtil.hpp     # Parse::u32/f32/vec3/boolean/trim — lenient (never throw), shared by scene + .arch parsing
    ObjectIds.hpp     # IdAllocator: stable never-reused object IDs; ensure() assigns/repairs per frame; indexOfId(); uniqueLabel()
    DefaultGround.hpp # makeDefaultGround(): the starter ground tile as a regular SceneObject (startup + File → New Scene)
  game/               # Runtime play (future: scripting)
    Player.hpp        # Player: WASD+jump+gravity+collision, noclip, eyePosition(), update()
    Camera.hpp        # Camera: azimuth/elevation, mouse look onCursorPos(), lookDir(), setLocked()
  editor/             # All ImGui authoring tools
    SceneUI.hpp       # SceneUI: main menu bar (File/Edit/Add/View) + FPS overlay + Scene window + drawViewport()
    SceneEditor.hpp   # SceneEditor: draw(objects, texCache, exeDir); per-object collapsing UI with rename, flat color, texture/normal swap, group, collidable, delete
    Dialogs.hpp       # SaveDialog, LoadDialog, AddDialog, SpawnDialog — each owns state + open()/draw()
    EditorWidgets.hpp # fileListItems(): shared ImGui file picker (Selectable per file matching extensions)
    Gizmo.hpp         # TransformGizmo: ImGuizmo move/rotate/scale on selected object; writes back pos/rot/scale (YXZ Euler extraction)
    Picking.hpp       # Viewport click-to-select: screen ray vs mesh triangles (model space, two-sided) + light markers picked in screen space; drawLightMarkers()
    UndoHistory.hpp   # UndoHistory: multi-level undo/redo (100 steps) via per-frame change detection — no explicit snapshot calls
shaders/
  default.vert      # Phong vert: outputs vNormal, vFragPos, vModelPos, vUV, vUV_Affine, vDiffuseColor, vUseVertexColor
  default.frag      # Point light frag: triplanar OR affine UV, normal mapping, flat color override, gl_FrontFacing correction
assets/
  Pieces/           # 79 binary FBX pieces (see Asset library section for full list)
  Archetypes/       # *.arch archetype definitions — copied next to the exe **only if missing** (editor edits live in build/; copy them back here to commit). Samples: pickup → coin → big_coin
  Scenes/           # archetype_demo.txt → copied to build; File → Load Scene → archetype_demo (ground + coins, one red override, one big_coin)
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

**Layering rule:** includes only point *down*: `editor/` → `game/` → `scene/` → `render/`. `render/` never includes `scene/`/`game/`/`editor/`; nothing outside `editor/` includes editor files. Always include with the folder prefix (`#include "scene/SceneObject.hpp"`), so a boundary crossing is visible at the include line. If shared logic is needed lower down (e.g. scripting wants ray-vs-mesh from `editor/Picking.hpp`), move that part down a layer rather than including upward.

## Dependencies (all via FetchContent)
| Lib | Version | Notes |
|-----|---------|-------|
| GLFW | 3.4 | X11 only, Wayland off |
| GLM | 1.0.1 | math |
| GLAD | v0.1.36 | GL 3.3 core |
| Assimp | v5.3.1 | FBX + OBJ importers (`ASSIMP_BUILD_FBX_IMPORTER ON`, `ASSIMP_BUILD_OBJ_IMPORTER ON`) |
| ImGui | v1.91.8 | FetchContent_Populate (no CMakeLists), sources added via target_sources |
| stb | master | header-only, stb_image.cpp provides the implementation TU |
| ImGuizmo | 1.10 | FetchContent_Populate; sources live in `src/` (`src/ImGuizmo.cpp` added via target_sources) |

## Key architecture decisions

### Shader
- Source-string constructor + `static Shader::fromFiles(vertPath, fragPath)`. Move ctor + move assignment.
- **Fails loudly:** compile errors (with stage name) and **link errors** are printed and leave `id = 0`; `isValid()` reports it. A missing/empty shader file → `readFile` prints the path and `fromFiles` returns an invalid shader. `main.cpp` exits with "Fatal: default shader failed…" instead of rendering black.

### Mesh
- Move-only (no copy). `static Mesh::load(path)` factory.
- Stores `boundsMin`/`boundsMax` in model-local space for AABB collision.
- Stores `defaultDiffuse` — reads `AI_MATKEY_COLOR_DIFFUSE` (`Kd`) from the first Assimp material on load; defaults to white if absent. Used to auto-fill `SceneObject::diffuseColor` in AddDialog.
- Vertex layout: `vec3 position, vec3 normal, vec2 uv` (stride = 8 floats), attribs 0, 1, 2.
- Keeps a CPU copy of the geometry (`cpuPositions`, `cpuIndices`, model space) for ray picking; moved along in the move ctor/assignment.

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
- Move-only RAII. `static Texture::load(path)` via stb_image (y-flip on). **Always loads as RGBA** (`stbi_load(..., 4)`, `GL_RGBA8`): grayscale images would otherwise overrun the buffer when read as RGB, and RGB rows not a multiple of 4 bytes would skew under the default `GL_UNPACK_ALIGNMENT`.
- `static Texture::solid(r,g,b[,a])` — 1×1 texture. `main.cpp` keeps `whiteTex` and binds it for any draw group whose color texture is missing/invalid (previously such objects showed the previous group's texture).
- `isValid()` checks `id != 0`. Binding is handled exclusively by `RenderDevice::bindTexture()`.

### TextureCache
- Same pattern as `MeshCache`: `std::map<string, Texture>`, returns stable `const Texture&`, deduplicates by path. `std::map` used so insertions never invalidate existing references.
- `get(path, wrap = Repeat)` — loads on first call, returns cached reference on subsequent calls.

### SceneObject
- Non-owning `Mesh*` (into `MeshCache`) and non-owning `const Texture*` (into `TextureCache`). Also stores `meshPath` and `texPath` (basenames relative to exe) for serialization.
- Archetype link: `archetypeName` ("" = plain object), non-owning `const Archetype* archetype` (into `ArchetypeCache`), `overrideMask` (`ArchField` bits the instance sets itself). `Archetype` is only forward-declared in `SceneObject.hpp`.
- Fields: `id` (stable `uint32_t`, see below), `pos`, `rot` (Euler degrees), `scale`, composed `glm::mat4 transform`, `texTile`, `collidable`, `groupName`.
- `type` (`Type::Mesh` / `Type::PointLight`) + `lightIntensity` (PointLight only; light color reuses `diffuseColor`).
- Flat color: `diffuseColor` (vec3, default white) + `useVertexColor` (bool, default false). When true, the fragment shader skips the texture sample and uses `diffuseColor` directly. Auto-initialized from `mesh->defaultDiffuse` in AddDialog.
- Per-object normal map: `normalTexPath` (basename, empty = use scene default) + non-owning `const Texture* normalTex` (nullptr = use scene default).
- `rebuildTransform()` composes translate → rotateY → rotateX → rotateZ → scale, **and caches `normalMat`** (`glm::mat3`, the inverse-transpose of the transform's 3×3) computed analytically as `R·S⁻¹` (rotation columns divided by scale; tiny scales clamped with sign kept, so scale 0 can't produce NaN). It's the only writer of `transform`/`normalMat`, so the cache can't go stale — anything that changes pos/rot/scale must call it (gizmo, resolve, serializer, editor all do). Both are derived fields: not saved, not compared by undo.
- No `draw()` method — rendering is exclusively through the instanced path in `main.cpp`.
- Copyable (`= default`; shallow copy is safe since all pointers are non-owning). Safe to store in `std::vector<SceneObject>` and snapshot for undo.

### Stable object IDs (scene/ObjectIds.hpp)
- `SceneObject::id` — `uint32_t`, 0 = unassigned. **Never reused**: `IdAllocator::next_` only grows (across delete, New Scene, load, undo), so a stored reference to a deleted object's ID fails to resolve instead of silently hitting a different object.
- `IdAllocator` is owned by `SceneUI` (`ids_`). `ensure(objects)` runs every frame in `drawViewport()` *before* `history_.track()`, so every creation path (Add, Paste, Add Light, New Scene, Load, legacy files) gets IDs without per-site code, and undo snapshots always contain IDs. It also repairs duplicates (first occurrence keeps its ID). `main.cpp` calls `sceneUI.ensureIds(objects)` once at startup.
- `raiseTo(n)` only raises the counter — used for a scene file's `nextId=`, so undoing back to a pre-load scene can't collide with loaded IDs. `ensure()` also bumps `next_` past any ID already present.
- `indexOfId(objects, id)` → index or -1. Use IDs, not vector indices or labels, for anything that must survive delete/undo (selection restore after undo already does).
- Editor shows `ID n` (disabled text) at the top of each expanded object.

### Archetypes (scene/Archetype.hpp, scene/ArchetypeCache.hpp) — steps 2–4 of the plan done
- **Status:** cache, resolution, scene-file save/load (delta), override tracking, and editor UI are live. `main.cpp` owns `ArchetypeCache archCache(meshCache, texCache, exeDir())`, passed through `SceneUI::draw` → `LoadDialog` / `AddDialog` / `SceneEditor` → `SceneSerializer::load`. Scene window shows `archetype: coin` next to the ID (red `(missing)` if the `.arch` file wasn't found); LoadDialog lists missing archetypes.
- **Where .arch files live:** next to the exe (build dir). CMake copies `assets/Archetypes/*.arch` there **only if the file doesn't exist yet** — editor writes (Apply/Create/Variant) happen in the build dir and would otherwise be clobbered by the next `cmake -B build`. Consequence: edits to `assets/Archetypes/x.arch` don't reach an existing build until you delete `build/x.arch` (or copy it over); editor-made archetypes must be copied back to `assets/Archetypes/` to be committed.
- **Editor UI (editor/SceneEditor.hpp, editor/Dialogs.hpp):**
  - **Add dialog** has **Mesh** / **Archetype** tabs (`ImGui::BeginTabBar`). Archetype tab lists `archCache.available()` (tooltip: parent + mesh); Add creates an instance at the player with no overrides and `resolve()`s it.
  - **Override markers:** tree nodes show `Rotation *` when any of their fields is overridden (`nodeLabel_`, label uses `###id` so the node's open state survives the marker toggling). Each overridden field gets a blue `revert` SmallButton (`revertButton_`): copies the inherited value back via `copyArchFields(obj, archetypeDefaults(arch), bit)`; `syncOverrides` then clears the bit. Covers rot, scale, flat color, diffuse, tile, color tex, normal tex, collidable, light color, intensity.
  - **Bottom of each expanded object** (`archetypeActions_`): plain objects → **Create Archetype…**; instances → `N overrides` + **Apply to Archetype** (disabled with no overrides or missing file), **Save as Variant…**, **Detach** (clears the link, keeps current values → plain object).
  - **Popups** are drawn at `SceneEditor::draw` level (`archetypePopups_`), like Delete, and target the object by **stable ID** (`archTargetId_` + `indexOfId`) so undo/delete while a popup is open can't hit the wrong object. Apply shows the field list and a warning; Create/Variant ask for a name (letters/digits/`_`/`-`, no overwrite; error shown inline, popup stays open).
  - Result/error of the last action shows as a dismissible line at the top of the Scene window (`archMessage_`).
  - **File → Reload Archetypes** (`SceneUI::reloadArchetypes`): `archCache.reloadAll()` then `resolve()` every object; overrides are kept; new cache errors are listed in the message line.
- **File writes (ArchetypeCache):** `writeFields(name, vals, mask, err)` edits an existing file in place — replaces matching `key=` lines (keeping trailing ` # comments`), leaves other lines/comments/`var.*` untouched, appends missing keys in canonical order, then `reload(name)`. `create(name, parent, vals, mask, err)` writes a new file (refuses invalid names and existing files), then `reload(name)` (so a previously-missing cached entry becomes found). `reloadAll()` re-parses every cached entry first, then relinks parents.
- **Apply** = `writeFields(name, obj, obj.overrideMask)` + `resolveInstancesOf`: the instance's overrides become inherited (mask → 0); other instances pick up the new values unless they override those fields. **Create** = `create(name, "", obj, archetypeFieldsFor(obj))` (fields that differ from engine defaults, plus `mesh`; lights: type/diffuse/intensity) and the object becomes an instance. **Variant** = `create(name, obj.archetypeName, obj, obj.overrideMask)` (prefab-variant style) and the object becomes an instance of the variant.
- **Undo caveat:** `.arch` file writes are not undoable. The object-side change (e.g. plain → instance) is. Undoing after Apply restores the old field values, which now differ from the updated archetype and therefore show up as overrides.
- `ArchField` bits: `Type` (archetype-only, never overridable), `Mesh`, `Tex`, `NormalTex`, `Rot`, `Scale`, `Tile`, `Collidable`, `FlatColor`, `Diffuse`, `Intensity`; `All`, `Overridable = All & ~Type`. Per-instance-only fields (`id`, `label`, `groupName`, `pos`) have no bit. Use `namespace AF = ArchField;` locally — **never `using namespace ArchField`** (its `Mesh` bit clashes with the `Mesh` class).
- `Archetype`: `name` (file stem), `parentName`, non-owning `parent`, `found`, `defined` (bits this file sets), `values` (a `SceneObject` used as field storage), `vars` (this file's `var.*`). `findVar(key)` walks up the chain; `allVars()` merges root→leaf (child wins).
- **The field table lives entirely in `Archetype.hpp`:** `ArchField` bits, `kArchFields[]` (bit → file key, canonical order), `copyArchFields`, `diffArchFields`, `formatArchField` (value → text), `parseArchField(obj, key, val)` (text → value, returns the bit or 0), `bindArchAssets(obj, mask, meshCache, texCache, dir)` (paths → cache pointers). Both `.arch` parsing (`ArchetypeCache::parseInto_`) and scene save/load (`SceneSerializer`) go through these; `UndoHistory::sameObj` uses `diffArchFields`. **Adding a field = a bit + a `kArchFields` entry + one branch in each of copy/diff/format/parse (+ `bindArchAssets` if it's an asset) — all in `Archetype.hpp`** — plus a `revertButton_` next to its widget in `SceneEditor`.
- **Override tracking = change detection.** `syncOverrides(objects)` runs every frame in `SceneUI::drawViewport()` (before `ids_.ensure` and `history_.track`): for each instance, `overrideMask = diffArchFields(obj, archetypeDefaults(arch)) & Overridable` (defaults memoized per archetype per call). A field is overridden exactly when its value differs from the inherited one — any edit path (Scene window, gizmo rotate/scale, texture pick) marks it; setting it back to the inherited value un-overrides it. `pos` is never an override (no bit).
- `archetypeDefaults(arch)`: engine defaults (`SceneObject{}`) then each archetype root→leaf. `resolve(obj)`: copies defaults into every field not in `obj.overrideMask` (Type always from archetype), then `rebuildTransform()`; no-op for plain objects. `resolveInstancesOf(objects, arch)` re-resolves instances of `arch` or any descendant.
- `ArchetypeCache(meshCache, texCache, dir)`: `get(name)` inserts the map entry *before* parsing (stable ref; recursive parent loads that loop back find it), then links the parent. Cycle rule: a parent link that would loop back is refused (that archetype becomes a root) and an error is recorded; `parent=self` likewise. Missing file → `found=false` (resolves to engine defaults); missing parent → parent entry with `found=false`. `reload(name)` re-parses in place (pointers from instances/children stay valid) — caller then runs `resolveInstancesOf`. `available()` lists `*.arch` stems; `errors()` collects messages (also printed to stderr).
- `.arch` format: same keys as scene files (`type`, `mesh`, `tex`, `normalTex`, `rot`, `scale`, `tile`, `collidable`, `flatColor`, `diffuse`, `intensity`) + `parent=` + `var.<name>=`. `#` comments, including trailing ` # ...` after a value. Unknown keys are reported, not fatal. Paths resolve relative to the archetype directory (= exe dir).

### SceneEditor
- `draw(vector<SceneObject>& objects, TextureCache&, exeDir)` — renders groups, then ungrouped objects. The ground is an ordinary object (no special section).
- Per-object `renderObj_()` renders collapsing headers with:
  - **Inline rename**: double-click header → `InputText` with live clash detection (red field) and Enter/click-away commit. Escape cancels.
  - **Position/Rotation/Scale** tree nodes with DragFloat widgets.
  - **Texture** tree node: "Flat Color" checkbox + inline `ColorEdit3` when enabled; tile drag; scrollable color texture picker; scrollable normal map picker (with "(default)" option to clear).
  - **Collidable** checkbox.
  - **Group** field: `TextDisabled` display + "Set" button → `InputText` with Enter/Escape handling.
- **Selection**: `selectedIdx_` (public int, -1 = none). Selected header rendered with `HeaderActive` tint.
- **Group rename**: double-click group header → `InputText`; Enter renames all objects in the group.
- **Delete**: `-` SmallButton triggers a `BeginPopupModal` confirm; adjusts `selectedIdx_`, `editingLabelIdx_`, `groupEditIdx_` after erase.

### Dialogs
- All dialog structs live in `Dialogs.hpp`. Convention: `void open(...)` sets a deferred `wantOpen_` flag; `draw()` calls `ImGui::OpenPopup` when the flag is set (so `open()` is safe to call from any ID-stack scope, e.g. the main menu bar) and returns `bool` true on confirm (SpawnDialog) or void (others). All four dialogs use this same deferred pattern.
- `SaveDialog` — filename input, saves via `SceneSerializer::save`.
- `LoadDialog` — scrollable picker of **scene files only** (`.txt` files passing `SceneSerializer::isSceneFile`, list rebuilt once when the dialog opens, sorted) + filename input; loads via `SceneSerializer::load`, stores `error` string for caller to display (distinct messages for not found / not a scene).
- `AddDialog` — mesh picker (`.fbx`/`.obj`), texture picker (`.jpg`/`.jpeg`/`.png`; defaults to `bricks_color.jpg`), label input (auto-filled from mesh stem). On add: auto-numbers duplicate labels, sets `obj.diffuseColor = obj.mesh->defaultDiffuse`, spawns at `playerPos` with `rot=(90,0,0)`.
- `SpawnDialog` — DragFloat XYZ + "Use Player Position" shortcut; returns true on confirm.

### SceneUI
- Header-only class (`SceneUI.hpp`, ~268 lines) that orchestrates the full ImGui UI.
- Owns: `SceneEditor editor_`, `SpawnDialog spawn_`, `SaveDialog save_`, `LoadDialog load_`, `AddDialog add_`, `ImGuiStyle defaultStyle_`, `scaleIdx_`, `showFps_`, `SceneObject clipboard_`, `bool clipboardValid_`, `TransformGizmo gizmo_`, `UndoHistory history_`, `IdAllocator ids_`.
- Public: `glm::vec3 pendingSpawn`; `bool hasPendingSpawn` — set by LoadDialog and SpawnDialog; read+cleared by `main.cpp` each frame.
- `init(const ImGuiStyle&)` — call once after `ImGui::CreateContext()`.
- `draw(cursorLocked, useAffineMapping&, useNormalMap&, noclip&, exeDir, meshCache, texCache, objects, playerPos, spawnPos&)` — early-return if cursor locked.
- **Main menu bar** (always drawn when unlocked):
  - **File**: New Scene (clears objects, re-adds default ground), Save Scene, Load Scene, Reload Archetypes.
  - **Edit**: Undo (Ctrl+Z), Redo (Ctrl+Y / Ctrl+Shift+Z), Copy (Ctrl+C), Paste (Ctrl+V) with enabled state tied to selection/clipboard; Set Spawn Point… (opens SpawnDialog).
  - **Add**: Object… (opens AddDialog), Point Light (calls `addLight()` helper — spawns a light at the player with a unique label).
  - **View**: FPS Counter toggle, Retro Texture Warp, Normal Mapping, Noclip, UI Scale submenu (Small/Medium/Large).
- All scene-authoring triggers live in the menu bar; the Scene window is now a pure inspector.
- **FPS overlay** — frameless semi-transparent window pinned below menu bar; toggled via View menu.
- **Scene window** — `AlwaysAutoResize`; contains load error text, the four dialog `draw()` bodies (Save/Load/Add/Spawn popups — invoked every frame so their modals can render), then `SceneEditor`.
- **Copy/paste**: the clipboard is a full `SceneObject` copy (`clipboard_`), so every field — archetype link, overrides, normal map, light settings — survives with no field list to maintain. Paste sets `id = 0` (fresh ID from `ids_.ensure`) and auto-numbers the label. Ctrl+C/V/Z/Y handled via both menu items and keyboard shortcuts (guarded by `!io.WantTextInput`).

### SceneSerializer
- `save(filePath, objects, spawnPos, const IdAllocator&)` / `load(filePath, meshCache, texCache, archCache, objects, spawnPos, IdAllocator&)` — header-only, no new dependencies.
- INI-style format: top-level `spawn=x y z` and `nextId=N`, then `[object]` sections. Three section kinds: plain mesh (full field list, unchanged from before), plain light (`type=light`), archetype instance (`archetype=name`, `id`, `label`, `pos`, optional `group`, plus **only overridden fields** — computed at save time via `diffArchFields` vs `archetypeDefaults`, so it doesn't depend on `syncOverrides` having run). Legacy `[platform]` sections (older files) load as an ordinary object; saves never write `[platform]`.
- Fields per section: `id`, `label`, `mesh`, `tex`, `pos`, `rot`, `scale`, `tile`, `collidable`, `flatColor`, `diffuse`, `normalTex`, `group`.
- Asset paths are basenames; resolved relative to the scene file's directory (= exe dir) on load.
- Load clears `objects` and sets `spawnPos`. Missing `spawn=` leaves `spawnPos` unchanged. `nextId=` raises the allocator; objects without (or with malformed) `id=` get fresh IDs at the end of load (`ids.ensure`). All numbers parse leniently (`parseU32`/`parseF`/`parseVec3`/`parseBool` — no `std::stoi`/`stof`, malformed input → 0). Load parses fields straight into a `SceneObject` with a `seen` bitmask; for instances `overrideMask = seen & Overridable`, then `resolve()`. Missing archetype file → instance keeps its overrides and gets engine defaults for the rest (and still saves as `archetype=name`). Handles `\r\n` line endings.
- Returns `LoadResult::{Ok, NotFound, NotAScene}`. `isSceneFile(path)` (any `[object]`/`[platform]` line or top-level `spawn=`/`nextId=` in the first 200 lines) is checked **before** `objects.clear()`, so loading e.g. `CMakeCache.txt` leaves the scene untouched. Caller checks `mesh->vao == 0` per object to detect missing FBX.
- Save writes `id`, `label`, `pos`, then the fields in mask `w` in `kArchFields` order via `formatArchField` (plain meshes: all mesh fields; plain lights: diffuse+intensity; instances: overrides only), then `group`. Load: non-field keys (`archetype`, `id`, `label`, `group`, `pos`) handled inline, everything else via `parseArchField` (unknown keys ignored), then `bindArchAssets(obj, seen, ...)`.

### TransformGizmo
- Owned by `SceneUI` (`gizmo_`); drawn from `SceneUI::drawViewport(cursorLocked, view, proj, objects)`, called from `main.cpp` right after `sceneUI.draw()`. Acts on `editor_.selectedIdx_`.
- Never stores the raw ImGuizmo matrix — writes back only the component being edited: translate → `pos` (`m[3]`), scale → column lengths (sign preserved), rotate → `eulerYXZDegrees()`, the inverse of `rebuildTransform()`'s Ry·Rx·Rz. At gimbal lock (|rot.x| = 90°, the default for added pieces) it keeps the old Z and solves Y so values don't jump.
- Point lights: translate only (gizmo built from `translate(pos)`).
- Undo: handled by `UndoHistory::track()`; `draw()` returns true while dragging, which `drawViewport` passes as "edit in progress" (ImGuizmo's own `IsUsing()` can go stale if the gizmo isn't drawn), so a whole drag = one step.
- Translate/Rotate use World axes unless "Local Space" is on; Scale is always local (ImGuizmo limitation).

### UndoHistory (multi-level undo/redo)
- Owned by `SceneUI` (`history_`). Two `std::deque<vector<SceneObject>>` stacks, capped at `kMaxSteps = 100`; a new edit clears redo.
- **Change detection, not explicit snapshots.** `track(objects, editInProgress)` runs once per frame at the end of `SceneUI::drawViewport()`. It keeps `settled_` (scene as of the last frame with no edit in progress). If nothing is in progress (`!ImGui::IsAnyItemActive()` and gizmo not dragging) and `objects` differs from `settled_` (field-by-field `sameObj`), `settled_` is pushed as one undo step.
- Consequence: *every* path that changes `objects` is undoable with no extra code — Scene-window widgets (drags, renames, colors, texture/normal picks, checkboxes, group edits), Add/Paste/Delete/Add Light, New Scene, Load Scene, gizmo. A continuous drag or a typing session collapses into one step.
- `sameObj()` = per-instance fields (`id`, `label`, `groupName`, `pos`, `archetypeName`, `overrideMask`) + `diffArchFields(a, b) == 0`, so any field in the archetype field table is automatically undoable. **A new per-instance-only field** (not in the table) must be added to `sameObj()` by hand.
- `undo()`/`redo()` set `settled_` to the restored state so the restore itself isn't recorded. `SceneUI::doUndoRedo()` re-selects the previously selected object by ID (`indexOfId`) if it still exists. `id` is part of `sameObj()`.
- Not undone: spawn point, View-menu toggles (they aren't in `objects`).

### Viewport selection (Picking.hpp)
- `SceneUI::drawViewport()` order each frame: light markers → gizmo (if enabled + selection) → click-to-select → `syncOverrides` → `ids_.ensure` → `history_.track`.
- Left-click picks only when `!io.WantCaptureMouse` (not over any ImGui window/menu/popup) and the gizmo isn't hovered/dragged (`gizmo_.active()`). Clicking empty space deselects.
- Lights first: nearest marker within 11 px of the cursor wins (markers draw on top). Otherwise the ray is transformed into each mesh's model space (unnormalized dir, so t stays in world units), AABB early-out, then Möller–Trumbore over all triangles, two-sided. Nearest t wins — exact silhouettes, so empty air inside a ramp's bounding box doesn't select it.
- Light markers: filled circle in the light's color on `ImGui::GetBackgroundDrawList()` (over the 3D scene, under ImGui windows); yellow ring when selected. Only shown while the cursor is unlocked.
- On viewport selection, `editor_.revealSelected_` opens the selected object's group header in the Scene window for one frame.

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
- Landing: checks feet Y against each collidable object's top within its XZ footprint, only if the player was on/above that top last frame, skipping any `blockedBy[i]` objects. No special ground case — the ground is just an object.
- Respawn: falls below `FALL_LIMIT = -20.0f` → teleport to `spawnPos_`.
- `eyePosition()` = `position + (0, 1.6, 0)`.
- `dt` is clamped to `0.05f` (20 fps floor) in `main.cpp` before passing to `player.update()`.
- **Noclip** (`bool noclip` param): skips all collision/gravity/jump. WASD moves horizontally, E ascends, Q descends. `verticalVelocity` zeroed each frame. Toggled via View menu; stored in `AppState::noclip`.

### Lighting
- Up to 16 point lights (`MAX_LIGHTS` in `default.frag`). Index 0 is always the player headlight at `player.eyePosition()` (white). Remaining slots are filled each frame from `objects` with `type == PointLight`.
- Uploaded as `u_LightCount`, `u_LightPos[16]`, `u_LightColor[16]` (pre-multiplied `diffuseColor * lightIntensity`) via `RenderDevice::setVec3Array`.
- Per-light diffuse with attenuation `1 / (1 + 0.14d + 0.07d²)`, summed, plus `0.15 * baseColor` ambient.
- Fragment normal uses interpolated `vNormal` (computed in vertex shader as `i_NormalMat * aNormal`). The normal matrix is cached on the object by `rebuildTransform()` (`SceneObject::normalMat`) and uploaded as a per-instance vertex attrib — no per-frame matrix inverse.
- Normal orientation: `geomN = normalize(vNormal) * (gl_FrontFacing ? 1.0 : -1.0)` — corrects for FBX winding without backface culling.

### Instanced rendering
- All mesh objects in `objects` (lights skipped) are rendered in one grouped pass — one `glDrawElementsInstanced` per unique **(mesh, colorTex, normalTex) triple**.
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
- Per instance: `memcpy` of `o->transform` (64 B) and the cached `o->normalMat` (36 B) — no per-frame inverse.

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
  - **File**: New Scene, Save Scene, Load Scene, Reload Archetypes
  - **Edit**: Undo (Ctrl+Z), Redo (Ctrl+Y), Copy (Ctrl+C), Paste (Ctrl+V), Set Spawn Point…
  - **Add**: Object…, Point Light
  - **View**: FPS Counter, Retro Texture Warp, Normal Mapping, Noclip (Q/E up/down), Transform Gizmo toggle, Gizmo Mode (Move/Rotate/Scale, Local Space), UI Scale (Small/Medium/Large)
- **FPS overlay** — frameless semi-transparent window pinned below menu bar; toggled via View menu.
- **Scene window** — `AlwaysAutoResize`; sections top-to-bottom:
  1. Red error text if last load failed
  2. The four dialog `draw()` bodies (Save/Load/Add/Spawn — no visible widgets until their popup opens)
  3. `SceneEditor` (groups + per-object collapsing headers)
- **Save dialog** (`BeginPopupModal`) — filename input (no `.txt`), preview line, Save/Cancel.
- **Load dialog** — scrollable list of scene files (non-scene `.txt` like `CMakeCache.txt` are hidden) + filename input, Load/Cancel. On failure: "File not found", "… is not a VLoom scene (scene left unchanged)", or a list of meshes with `vao == 0` / missing archetypes.
- **Add Object dialog** — **Mesh** tab (scrollable mesh picker + texture picker) or **Archetype** tab (list of `.arch` files) + label input. Add disabled until something is selected in the active tab. New object: `rot=(90,0,0)`, `scale=(1,1,1)`, diffuse auto-loaded from MTL.
- **Spawn dialog** — DragFloat XYZ + "Use Player Position" shortcut, Set/Cancel.
- **Keyboard shortcuts** (active when `!io.WantTextInput`): Ctrl+C, Ctrl+V, Ctrl+Z, Ctrl+Y / Ctrl+Shift+Z, 1/2/3 gizmo mode.

### Controls
| Key | Action |
|-----|--------|
| WASD | Move |
| Space | Jump |
| Mouse | Look (FPS) |
| Tab | Toggle cursor lock / show ImGui UI |
| F1 | Wireframe debug mode (also prints pos/collision/grounded 1×/sec) |
| Q/E | Descend/Ascend (noclip mode only) |
| Ctrl+Z / Ctrl+Y (Ctrl+Shift+Z) | Undo / Redo (cursor unlocked) |
| Left-click (cursor unlocked) | Select object / light under cursor; empty space deselects |
| 1/2/3 | Gizmo Move/Rotate/Scale (cursor unlocked) |
| Ctrl (hold while dragging) | Snap gizmo: 0.5 units / 15° / 0.1 scale |
| Escape | Quit |

## Implemented features
- ~~**Modular ground**~~: no special `platform` object. The ground is `objects[0]` at startup (from `makeDefaultGround()`); it can be moved, deleted, copied, gizmo'd, grouped. File → New Scene clears objects and re-adds a default ground tile.
- ~~**Save/load scene**~~: `SceneSerializer.hpp`, INI-style `.txt` next to the exe. Saves spawn and all scene objects (ground included).
- ~~**Add Object in-editor**~~: "Add Object" button opens FBX picker popup; spawns at player position with auto-numbered label.
- ~~**Instanced rendering**~~: groups by (mesh, colorTex, normalTex) triple, one `glDrawElementsInstanced` per group. 120-byte `InstanceData`; per-instance attribs 3–12; lazy VAO augmentation.
- ~~**OBJ support**~~: `ASSIMP_BUILD_OBJ_IMPORTER ON`. OBJ meshes load and render. `modular_terrain_collection/` contains 100+ beach/cave terrain OBJs with 35 flat-color Kd-only materials.
- ~~**Vertex color / MTL diffuse fallback**~~: `useVertexColor` + `diffuseColor` on `SceneObject`; `Mesh::defaultDiffuse` from `AI_MATKEY_COLOR_DIFFUSE`; "Flat Color" checkbox + color picker in editor; serialized as `flatColor`/`diffuse` in scene files.
- ~~**Per-object normal maps**~~: `normalTexPath`/`normalTex` on `SceneObject`; selectable per-object in editor; normal map is part of the instanced group key; falls back to scene default.
- ~~**Main menu bar**~~: File/Edit/View menus replacing in-window buttons and checkboxes; keyboard shortcuts (Ctrl+C/V/Z) wired through both menu items and direct key handling.
- ~~**N point lights**~~: `SceneObject::Type` enum (`Mesh`, `PointLight`). Lights live in `objects` vector alongside meshes. Player headlight is always index 0; scene lights collected each frame and uploaded as `u_LightPos[16]` / `u_LightColor[16]` (pre-multiplied `color * intensity`) uniform arrays. Fragment shader loops over `u_LightCount`. Editor shows position/color/intensity UI for lights. Serialized as `type=light` sections (no mesh/tex fields). Added via **Add → Point Light** (`SceneUI::addLight()`). Lights excluded from instanced draw list and don't collide.

## TODO
- **FBX node rotations are ignored (decide + fix soon, before more content exists).** `Mesh::load` uses vertices in mesh-local space and ignores the Assimp node transform. All 75 pieces in `assets/Pieces/` carry one: Blender export scale ×100 (correct to ignore), the piece's position in the source .blend (correct to ignore), and a **rotation — the real reason added pieces need `rot=(90,0,0)`**. The rotation is *not* uniform: most pieces are −90° X, but `coin.fbx` is 0° (hence `coin.arch` needs `rot=0 0 0`) and several are combos like (90,0,−90) / (0,90,90), so the blanket 90° default is wrong for those. **Fix:** in `Mesh::load`, walk the node tree and bake only the accumulated *rotation* into positions and normals (not translation/scale); bounds and `cpuPositions` follow. Then pieces load upright with `rot=0 0 0`. **Breaking change:** existing scenes and `pickup.arch` have the 90° compensation baked in — needs a one-time migration (e.g. a scene-file `version=` key; on load of an old file, subtract each mesh's baked rotation from `rot`). OBJ files in `modular_terrain_collection/` have identity node transforms (unaffected). AddDialog's default `rot=(90,0,0)` becomes `(0,0,0)`.
- **Bundle engine state into `Scene` + `Assets` structs (do before scripting).** `SceneUI::draw` takes 12 parameters and adding `ArchetypeCache` meant touching 5 signatures. Proposed: `struct Scene { std::vector<SceneObject> objects; glm::vec3 spawnPos; IdAllocator ids; }` (scene/) and `struct Assets { MeshCache meshes; TextureCache textures; ArchetypeCache archetypes; std::filesystem::path dir; }` (scene/, since ArchetypeCache is scene-layer). Pass `Scene&`/`Assets&` to SceneUI, dialogs, serializer, and later the scripting layer. Move `IdAllocator` out of `SceneUI` into `Scene` (IDs are scene state, and scripts will need to allocate them).
- **Move scene rendering out of `main.cpp` into `scene/SceneRenderer.hpp` (do before scripting).** ~70 lines of light collection, (mesh, tex, normalTex) grouping, and `InstanceData` packing live in the main loop. Extract `collectLights(objects, headlight)` and `drawScene(rd, objects, fallbackTex, defaultNormal)`. Also give the light limit one home: it's `16` in `main.cpp` and `MAX_LIGHTS 16` in `default.frag` — define a C++ constant and inject it into the shader source (or at least `static_assert`-style comment both).
- **Low priority / fine for now:** `SceneEditor.hpp` is ~480 lines (split the archetype UI into its own header if it keeps growing); the render loop allocates its vectors/map each frame and `Player` recomputes every `worldAABB()` twice per frame (cheap at current object counts); `TextureCache` keys by path only, ignoring `wrap` (nothing uses a non-default wrap yet).
- **Archetypes + ArchetypeCache (next big feature — before scripting).** Data-driven object types with single inheritance, like Unity prefab variants / Godot inherited scenes / HPL `.ent` files. Chosen over C++ subclasses (`class Coin : SceneObject`) because:
  - **Instancing:** archetype instances share the same cached `Mesh*`/`Texture*` → automatically one `glDrawElementsInstanced` per (mesh, tex, normalTex) group. Per-instance overrides of color/tile/transform live in `InstanceData` and don't split batches. Virtual per-subclass `draw()`/`update()` and `vector<unique_ptr<Base>>` would fight batching and scatter objects across the heap.
  - **RAII/ownership:** fits the existing rule "caches own, objects hold non-owning pointers". `SceneObject` stays a flat, copyable value → `UndoHistory` snapshots, clipboard, and serializer keep working (polymorphic objects would need virtual `clone()` + deep copies).
  - **No recompile per new type:** new props are data files.

  **Design**
  - **Archetype file** (`*.arch`, INI style like scene files, lives next to the exe):
    ```ini
    parent=pickup          # optional single inheritance
    mesh=coin.fbx
    tex=bricks_color.jpg
    scale=0.5 0.5 0.5
    collidable=0
    trigger=1              # (planned) non-solid overlap volume
    script=coin.py         # (later, scripting)
    var.value=1            # custom key/values for scripts
    ```
    Any `SceneObject` field may appear; absent fields inherit from the parent (or engine defaults).
  - **`Archetype` struct:** name, `const Archetype* parent` (non-owning), a set of *defined* fields (which keys this file sets) + their values, `vars` map. Copyable plain data.
  - **`ArchetypeCache`:** same pattern as `MeshCache`/`TextureCache` — `std::map<std::string, Archetype>` so references stay stable; `get(name)` loads once and recursively loads the parent; detects parent cycles (error + treat as no parent). Resolves `mesh`/`tex` through `MeshCache`/`TextureCache`, so GPU resources stay owned by those caches. `reload(name)` for editing.
  - **`SceneObject` additions:** `std::string archetypeName` + non-owning `const Archetype* archetype` (nullptr = plain object, current behavior); `uint32_t overrideMask` (bit per overridable field: mesh, tex, normalTex, rot, scale, tile, collidable, flatColor, diffuse, intensity, …; pos is always per-instance). (`id` already exists.)
  - **Resolve-on-change, not per frame:** `resolve(obj)` walks engine defaults → archetype chain (root first) → instance overrides, and writes final values into the ordinary flat fields (`mesh`, `tex`, `scale`, `diffuseColor`, …), then `rebuildTransform()`. Called on load, add, paste, override revert, and for every instance when an archetype changes. Render loop, `Player` collision, and picking keep reading flat fields only → zero per-frame cost, no renderer changes.
  - **Override tracking:** implemented as change detection (`syncOverrides`) — see "Archetypes" above.
  - **Serialization (delta):** an instance writes `archetype=coin`, `id`, `label`, `pos`, plus only fields whose override bit is set. Plain objects (no archetype) save exactly as today → old scenes load unchanged. On load: set fields from file, mark them overridden, `resolve()`.
  - **Editor UI:**
    - Add dialog: second list of `*.arch` archetypes alongside raw meshes.
    - Scene window: show `archetype: coin` under the header; overridden fields marked (e.g. colored label) with a per-field "Revert" (clears bit, re-resolves).
    - "Apply to Archetype": write the instance's overridden fields into the `.arch` file, clear its bits, re-resolve all instances.
    - "Create Archetype from Object": save a plain object's fields as a new `.arch` and convert it to an instance.
    - Archetype editor window (later): edit an archetype directly; live-updates all instances.
  - **Undo:** add `archetypeName` + `overrideMask` to `UndoHistory::sameObj()` (`id` is already there). Archetype *file* edits aren't in `objects`, so they're not undoable by the current history — either snapshot archetype state alongside objects or accept it as non-undoable (decide when implementing).
  - **Copy/paste:** done — clipboard is a `SceneObject` copy.

  **Build order**
  1. ~~**Stable object IDs**~~ — done (`scene/ObjectIds.hpp`, see "Stable object IDs" above).
  2. ~~`Archetype` + `ArchetypeCache` + `resolve()`~~ — done (see "Archetypes" above; not yet wired into the app).
  3. ~~Delta serialization + override mask~~ — done (scene files, `syncOverrides`, `ArchetypeCache` in `main.cpp`, clipboard as `SceneObject`).
  4. ~~Editor: Add-from-archetype, override markers, Revert, Apply to Archetype, Create Archetype~~ — done (plus Save as Variant, Detach, File → Reload Archetypes). Still open from the original list: a dedicated archetype editor window (edit an `.arch` directly with live preview).
  5. `var.*` custom variables (feeds scripting).
  6. Then scripting attaches per-archetype (`script=` field).

  **Out of scope for now:** nested archetypes (an archetype containing child objects — Unity's nested prefabs), multiple inheritance, an ECS/SoA data layout (only worth it at tens of thousands of objects), Source-style I/O wiring (scripts cover it).

- **Python scripting hook (after archetypes).** Goal: let gameplay be defined in scripts rather than hard-coded prop types, so any interaction (coins, spikes, keys/doors, moving platforms, triggers, custom rules) can be written without touching C++.
  - Embed CPython via **pybind11** (`pybind11::embed`, FetchContent) — needs a Python dev install on Linux and a bundled embeddable Python on the Windows/MinGW build; check that cross-compile story early (alternatives if it's painful: pocketpy — header-only Python-like — or Lua/sol2).
  - `script` field set primarily on archetypes (`script=coin.py`), overridable per instance like any other field; add it to `UndoHistory::sameObj`. Scripts live next to the exe like other assets. Script vars come from the archetype's `var.*` entries.
  - Script API sketch: callbacks `on_start(self)`, `on_update(self, dt)`, `on_touch(self, other)` / `on_player_enter(self)` / `on_player_exit(self)`; engine module exposing the object (pos/rot/scale/color/visible/collidable, read-write), the player (pos, velocity, respawn), `find(label)`, `spawn(...)`, `destroy(obj)`, per-object `state` dict, simple global vars.
  - Engine side: player-vs-object overlap events (AABB, already computed in `Player`), a non-solid trigger flag (overlaps but doesn't collide), deferred spawn/destroy (don't mutate `objects` mid-iteration), and stable object IDs instead of vector indices (indices shift on delete/undo).
  - Edit vs play: scripts should only run in a "Play" mode started from a snapshot of `objects`, and stopping restores the snapshot — otherwise script mutations end up in undo history and saved scenes.
  - Hot-reload scripts on file change; print Python errors to an in-editor console instead of crashing.

## Known issues / gotchas
- **Deleting every ground tile = endless fall.** Player drops below `FALL_LIMIT`, respawns, falls again. Recover with Ctrl+Z, File → New Scene, or noclip.
- **Landing requires being above the top last frame.** With no special ground case, falling into the side of the ground (below its top) drops you through instead of popping up. Normal walking/jumping is unaffected.
- **Startup position ignores the saved spawn.** `main.cpp` still starts the player at `(0, groundTopY + 0.1, -5)` from `objects[0]`; only loading a scene / Set Spawn Point applies `spawnPos`.
- **Gizmo rotate rewrites Euler angles.** Values are equivalent but may be re-expressed (range [-180,180], X in [-90,90]); at |rot.x| = 90° Z is kept and Y solved.
- **`imgui.ini` is tracked** but just holds window layout from the last run — usually leave it out of commits.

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
