# DistImGuiRichMd — design

## Goal

Turn [imgui_rich_md](https://github.com/pthom/imgui_rich_md) into an isolated distimgui widget
plugin in its own repository, the same way `DistVisualNodeSystem` and `DistImGuiColorTextEdit` are
built:

- the upstream sources are used **unmodified** and are not committed here; they are downloaded at
  configure time from pinned commits and checked by SHA-256;
- the plugin compiles them against the host's Dear ImGui headers for types and enums only;
- every Dear ImGui call is implemented in `src/imgui_tunnel_shim.cpp` and forwarded to the host
  through `distimgui_ui_tunnel` (host services version 5, UI tunnel version 4);
- the host-facing API (`include/distimgui_richmd/richmd.hpp`) is a set of free functions on integer
  context handles; `RichMd::Context`, the renderer and all memory stay inside the plugin.

## Upstream pins

| Source | Commit | Archive SHA-256 |
|---|---|---|
| `pthom/imgui_rich_md` | `933764299f0231931f676fa546d889f1135f763b` | `be8d2d1745ca24b288a6ff09460e3d2b93c094c683e61ed1f1062d3049fefe65` |
| `mity/md4c` | `f9e5eb232b95b737373ae706648cb75bd259ed1a` | `8e6308201bd2a5274cdc9d1018ba3aa939b7711ed5cad61e907b9242da9925b6` |

`cmake/VendorRichMd.cmake` downloads and extracts both archives under `build/_vendor/` (the same
pattern as `DistVisualNodeSystem`). `DISTRICHMD_SOURCE_DIR` and `DISTRICHMD_MD4C_SOURCE_DIR` allow
local copies.

Compiled upstream translation units: `rich_md.cpp`, `narrative_programming.cpp`,
`internal/rich_md_renderer.cpp`, `internal/rich_md_search.cpp`, the Mermaid backend
(`backends/mermaid/*.cpp`), `third_party/stb_image_impl.cpp`, `md4c.c`, `entity.c`, plus the
generated embedded-assets translation unit. Compile definitions: `IMGUI_RICHMD_WITH_MERMAID`,
`IMGUI_RICHMD_EMBED_ASSETS`. Not compiled: `backends/latex`, `backends/code_editor`,
`internal/rich_md_url_download.cpp`.

The embedded assets (four Roboto faces, Inconsolata Medium, the broken-image PNG) are compressed
with the upstream `imgui_richmd_embed_files` CMake helper at build time; the plugin inflates them
with `stbi_zlib_decode_malloc_guesssize_headerflag` from the bundled `stb_image`.

## Host services and UI tunnel version 4

imgui_rich_md needs more of Dear ImGui than the earlier plugins, so the UI tunnel grew to version 4
(195 calls, append-only over versions 1–3). New in version 4:

- **frame state**: config/backend flags, key shift, active id, window scroll/scroll-max, work rect
  and decoration sizes (`DecoInnerSizeY1`, `DecoOuterSizeY1`);
- **fonts**: `get_font_baked_ascent`, `get_font_atlas_texture`, `font_calc_text_size`,
  `font_calc_word_wrap_position`; the library's `ImFont::CalcTextSizeA` and
  `CalcWordWrapPosition` forward to the host font registered by `font_add_from_memory`;
- **state storage**: `state_get_int`/`state_set_int`, `_bool`, `_float` on the host window's
  `ImGuiStorage` (used for folded headings and `<details>`);
- **queries**: cursor pos (x/y), item rect min/max/size, item id, frame count, mouse clicked count,
  any-item-hovered, item-active, mouse pos valid, rect visible, drag threshold, key chord with
  flags/owner, text line height, window height;
- **item interaction**: value-based `button_behavior` (pressed/hovered/held bits), `item_add`,
  `set_active_id`, `clear_active_id`, `keep_alive_id`, `focus_current_window`, `error_log`,
  `render_arrow`;
- **widgets**: `begin_combo`/`end_combo`, `begin_tab_bar`/`end_tab_bar`,
  `begin_tab_item`/`end_tab_item` (value-based `p_open`), `tab_item_button`,
  `begin_table`/`end_table`/`table_next_row`/`table_next_column`, `collapsing_header`,
  `set_next_item_open`, value-based `selectable`, `small_button`, `arrow_button`, `bullet`,
  `new_line`, `begin_group`/`end_group`, `indent`/`unindent`, `align_text_to_frame_padding`,
  `set_cursor_pos`/`set_cursor_pos_y`, `set_tooltip`, `text_disabled`, `text_wrapped`, `text_link`,
  `input_text_with_hint`;
- **draw list**: `draw_convex_poly_filled`, `draw_concave_poly_filled`, `draw_ellipse`,
  `draw_ellipse_filled`, `draw_triangle_filled`, `draw_text_font` (explicit font id and size).

Text arguments that can be long (`error_log`, `set_tooltip`, `text_disabled`, `text_wrapped`,
`input_text_with_hint` initial text, font measurement/wrapping and `draw_text_font`) travel in the
variable-length blob, so they are not limited to the fixed 512-byte text field. The broker bridge
(`src/broker/ui_shim.cpp` + `src/broker_client/ui_dispatch.cpp` in distimgui) covers all 195 calls
with opcodes `1..195` (`distimgui_broker_ui_ops.h`), so the plugin also runs inside
`distimgui_broker.exe`.

## Shim (`src/imgui_tunnel_shim.cpp`)

The shim defines the Dear ImGui symbols the upstream sources link against and keeps a fake context
built from the host snapshot on every plugin call:

- `ImGuiContext` / `ImGuiWindow` / `ImFontAtlas` / `ImFontBaked` / `ImDrawList` are raw storage
  filled from `get_frame_state` / `get_style`; fake `ImGuiWindow` objects are keyed by host window
  id and refreshed after child/popup/tooltip/combo calls that change the host's current window.
  `g.FontStack` / `g.FontSizeBase` are kept so `RichMd`'s font-scale computation works;
- `ImFontAtlas::AddFontFromMemoryTTF` calls `font_add_from_memory` (the host copies the bytes) and
  returns a fake `ImFont*` mapped to the host font id; `PushFont`/`PopFont` call `push_font_id` /
  `pop_font` and maintain the local font stack, `GetFontBaked()` reflects the host ascent;
- `ImDrawList` methods forward to the tunnel draw calls; clip rects and channels are tracked;
- `ImGuiStorage` methods forward to the host state storage; `GetStyleColorVec4` reads the host
  style colour (including pushed colours);
- `ImGui::Image` passes the host texture id (created by the plugin's `HostServices::UploadRgba`
  through `host->texture_create`) to the tunnel, which resolves it to the host `ImTextureRef`;
- pure helpers (`ColorConvert*`, UTF-8 helpers, `ImHashStr`, `ImStrncpy`) are implemented locally;
- `ImGui::InputTextWithHint` uses the host-owned buffer of UI tunnel v4 (`input_text_with_hint`,
  `input_text_result`) and copies the edited text back; the callback argument is not invoked.

## Plugin (`src/plugin.cpp`)

- `PluginInit` checks host services v5 and UI tunnel v4 (specific functions), sets
  `RichMd::HostServices` (`UploadRgba` creates host textures with a `keepAlive` deleter calling
  `texture_destroy`; `Log` records the last message), and registers the tunnel module `"richmd"`.
- `CreateContext`/`CreateContextEx` call `RichMd::CreateContext` (options from flags), install an
  `OnOpenLink` callback that records the URL, and return a handle. `Render*`/`BeginDocument`/
  `EndDocument`/`RenderFolding`/`ScrollToHeading` call `ImGuiTunnel_BeginFrame()`, set the current
  context, run the library, and call `ImGuiTunnel_EndFrame()`, so each call is self-contained on
  the host's current window.
- Heading getters read `RichMd::LastRenderHeadings()`; `TakeLinkClick` and `TakeLog` pop the last
  clicked URL and the last log message; `DestroyContext` destroys the context (freeing its textures
  through the `keepAlive` deleters) and clears the slot.
- Manifest: module `richmd`, services 5..5, capability `ui_tunnel=4`, 22 widgets.

## Limitations

- LaTeX, code-editor highlighting and URL image download are not compiled.
- `mergeFonts` returns the base font instead of merging glyphs (the tunnel registers whole fonts).
- InputText callbacks are not invoked (search field history/select-all shortcuts).
- Broker mode: `text_unformatted` (and `Text`/`TextUnformatted`) is limited to 511 bytes per call;
  `InputText` results to 4095 bytes.
- The plugin call boundary is per function call; a host that calls `BeginDocument`, `Render` and
  `EndDocument` separately gets one `BeginFrame`/`EndFrame` per call (fine within one host frame).
