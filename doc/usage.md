# Using DistImGuiRichMd

`DistImGuiRichMd` packages the widget library as a **distimgui** widget plugin. The host
application can call the free functions declared in `distimgui_richmd/richmd.hpp` (integer
handles, plain values and `std::string`s), or in `STATIC`/`SHARED` include and use the original
upstream `RichMd` API directly.

The same header and library sources build in three independent modes:

| Mode | CMake target | Library | Header macro |
|---|---|---|---|
| Static | `DistImGuiRichMd::plugin_static` | `libdistimgui_richmd_static.a` | `DISTIMGUIRICHMD_STATIC` |
| Shared | `DistImGuiRichMd::plugin_shared` | `libdistimgui_richmd_shared.dll` | `DISTIMGUIRICHMD_SHARED` |
| Isolated | `DistImGuiRichMd::plugin_iplugin` | `libdistimgui_richmd_iplugin.dll` | `DISTIMGUIRICHMD_IPLUGIN` |

If no mode macro is defined the header defaults to `IPLUGIN` (calls are no-ops/default values when
the plugin is not loaded). `STATIC`/`SHARED` require the linked library; their wrappers call the
linked upstream `RichMd` functions directly and the host Dear ImGui directly. `IPLUGIN` uses the C
ABI, host services range 5..5 (current host services v7 is append-only compatible) and UI tunnel v6;
its tunnel module is `richmd`. In `STATIC`/`SHARED`
`Initialize()` registers the `richmd` tunnel table idempotently for Lua/IPLUGIN-style dispatch;
the direct wrappers do not use it.

In `STATIC`/`SHARED` the unmodified upstream headers are installed under
`include/imgui_rich_md/` and the plugin target propagates `include/` and `include/imgui_rich_md/`.
Original API code can include `"imgui_rich_md/rich_md.h"` and use `RichMd::Context`,
`RichMd::CreateContext`, `RichMd::Render`, etc. Upstream documentation:
[imgui_rich_md docs](https://github.com/pthom/imgui_rich_md/tree/main/docs) and
[README](https://github.com/pthom/imgui_rich_md/blob/main/README.md). The upstream API uses the
same `RichMd` namespace as the wrapper, so keep those translation units separate.

| Item | Value |
|---|---|
| Public header | `distimgui_richmd/richmd.hpp` (C++17, header-only) |
| Upstream headers (STATIC/SHARED) | installed under `include/imgui_rich_md/` (`rich_md.h`, `rich_md_host.h`, `narrative_programming.h`, backends) |
| Library names | `libdistimgui_richmd_static.a`, `libdistimgui_richmd_shared.dll`, `libdistimgui_richmd_iplugin.dll` |
| Tunnel module name (IPLUGIN) | `richmd` |
| Host services (IPLUGIN) | services range **5..5** (current host v7 compatible) with UI tunnel version **6** |
| Lifecycle | `Available()`, `Initialize()`, `Shutdown()` in every mode |
| Manifest (IPLUGIN) | module `richmd`, services 5..5, capability `ui_tunnel=6`, `latex=true`, 23 widgets |

## 1. Interface in the host application (distimgui side)

### 1.1 Build and link

The host consumes the installed distimgui and plugin CMake packages:

```cmake
find_package(DistImgui CONFIG REQUIRED)
find_package(DistImGuiRichMd CONFIG REQUIRED)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE
    DistImGuiRichMd::plugin_static)   # or plugin_shared / plugin_iplugin
```

The plugin target propagates its mode macro and the required distimgui runtime/tool dependencies.
In IPLUGIN mode the application additionally links the isolated-plugin host support
(`DistImgui::dist_imgui_loader`, `DistImgui::dist_imgui_host_services`,
`DistImgui::dist_imgui_widget_tunnel`, `DistImgui::dist_imgui_abi`), which is provided by the
installed package when `IPLUGIN_SUPPORT=ON`.

The public header includes `imgui.h` because the API takes Dear ImGui types and flags.

### 1.2 Initialising the plugin

STATIC and SHARED need no loading and no host services:

```cpp
#include "distimgui_richmd/richmd.hpp"

if (!RichMd::Available() || !RichMd::Initialize()) { /* cannot happen in direct modes */ }

int md = RichMd::CreateContextEx(RichMd::ContextFlag_WithLatex);
// each frame, inside an open host window:
RichMd::RenderDocument(md, "##readme", "# Hello\n\nSome **markdown** text.");
RichMd::DestroyContext(md);

RichMd::Shutdown();
```

`Available()` returns true in STATIC/SHARED. `Initialize()` registers the `richmd` tunnel table
idempotently (using the host services instance) and returns true, so Lua/tunnel clients can still
dispatch calls in direct builds. In IPLUGIN, `Available()` checks whether the module is loaded and
`Initialize()` returns `Available()`; the plugin is loaded with the standard distimgui loader and
receives the host services table (declared range 5..5, UI tunnel v6), registering its widget table
under `richmd`:

```cpp
#include "distimgui_richmd/richmd.hpp"

#include "imgui.h"
#include "host/distimgui_host_services.h"
#include "host/distimgui_plugin.h"
#include "loader/distimgui_loader.h"

distimgui_plugin_handle* plugin = distimgui_loader_plugin_open("libdistimgui_richmd_iplugin.dll");
if (plugin == nullptr) { /* distimgui_loader_error() */ }
const char* reason = nullptr;
if (distimgui_loader_plugin_init(plugin, distimgui_host_services_instance(), &reason) != DISTIMGUI_PLUGIN_OK) {
    /* reason */
}
if (RichMd::Available() && RichMd::Initialize()) {
    /* use the API */
}
distimgui_loader_plugin_shutdown(plugin);
distimgui_loader_plugin_close(plugin);
```

### 1.3 How the header functions behave

In `STATIC`/`SHARED`, every function in `namespace RichMd` calls the linked upstream `RichMd` API
directly (context handles are integers to real `RichMd::Context` objects); no `distimgui_arg` or
tunnel invocation is used. In `IPLUGIN`, every function is one widget tunnel call in the module
`richmd`:

```cpp
inline int GetHeadingCount(int context)
{
    distimgui::client::Call call("richmd", "GetHeadingCount");
    call.i(&context);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}
```

- **Contexts.** A context handle (`>= 1`) is a `RichMd::Context*` inside the plugin; `0` means
  failure. Every call sets the plugin's current context to that handle before running.
- **Strings.** Markdown is passed as a `const char*` (copied by the tunnel); returned strings
  (`GetHeadingText`, `GetHeadingSlug`, `TakeLinkClick`, `TakeLog`, `GetVersion`) are copied into
  host `std::string`s; the helper uses a 1024-byte stack buffer and retries with a heap buffer for
  longer results.
- **Frame rule.** `Render`, `RenderRaw`, `RenderDocument`, `BeginDocument`/`EndDocument`,
  `RenderFolding` and `ScrollToHeading` touch Dear ImGui and must be called inside a host Dear ImGui
  frame, inside an open host window. Each of these plugin calls is bracketed with the UI tunnel's
  `BeginFrame`/`EndFrame` (frame-state snapshot, style copy, `WantCaptureMouse` write-back).
- **Errors.** Invalid handles return `0`/`false`/empty strings; drawing calls return `false` when
  the call fails. The host never sees a C++ exception (upstream invalid LaTeX formulas are caught
  inside the library and shown as source text).
- **Threading.** All calls are UI-thread calls, on the same thread as the host Dear ImGui frame.
- **Pinning.** Because `imgui_rich_md`'s LaTeX wrapper registers a process-exit handler for
  MicroTeX teardown, `PluginInit` pins the plugin module (`GetModuleHandleExW(... PIN)` on Windows,
  `-Wl,-z,nodelete` on Linux): `distimgui_loader_plugin_close` unloads the plugin's state but the
  DLL code stays mapped until process exit. Closing and re-opening the plugin in one process is
  therefore not a fresh MicroTeX initialisation.

### 1.4 Calling the plugin through the broker

The header functions use the in-process tunnel registry. In `distimgui_broker.exe`, call the same
module with `distimgui_broker_call()` and `distimgui_arg` descriptors:

```cpp
#include "host/distimgui_broker.h"

distimgui_broker* broker = distimgui_broker_start(broker_exe, plugin_dll, &caps, &reason);

// CreateContextEx(ContextFlag_WithLatex): flags = 1 << 7 = 128
int32_t flags = 128;
distimgui_arg context_args[1] = {};
context_args[0].kind = DISTIMGUI_ARG_INT;
context_args[0].value = &flags;
int32_t context = 0;
distimgui_broker_call(broker, "richmd", "CreateContextEx", context_args, 1, &context);

// RenderDocument(context, "##readme", markdown) inside a host frame:
const char* id = "##readme";
const char* markdown = "# Broker\n\n$E = mc^2$ and $\\frac{1}{2}$\n";
distimgui_arg render_args[3] = {};
render_args[0].kind = DISTIMGUI_ARG_INT; render_args[0].value = &context;
render_args[1].kind = DISTIMGUI_ARG_STR; render_args[1].value = const_cast<char*>(id);
render_args[2].kind = DISTIMGUI_ARG_STR; render_args[2].value = const_cast<char*>(markdown);
int32_t rendered = 0;
distimgui_broker_call(broker, "richmd", "RenderDocument", render_args, 3, &rendered);

int32_t heading_count = 0;
distimgui_arg context_arg[1] = {};
context_arg[0].kind = DISTIMGUI_ARG_INT;
context_arg[0].value = &context;
distimgui_broker_call(broker, "richmd", "GetHeadingCount", context_arg, 1, &heading_count);

distimgui_broker_call(broker, "richmd", "DestroyContext", context_arg, 1);
distimgui_broker_stop(broker);
```

For hosts that work without the plugin header, distimgui ships the header-only C++17/20 helper
`sdk/distimgui_broker_client.hpp` (`distimgui::broker::Session`/`Call`), which builds the argument
list and handles statuses without raw `distimgui_arg` arrays:

```cpp
#include "sdk/distimgui_broker_client.hpp"

distimgui::broker::Session session = distimgui::broker::Session::start_widget(broker_exe, plugin_dll, &caps, &reason);
int32_t flags = 128;  // ContextFlag_WithLatex
auto create = session.call("richmd", "CreateContextEx", flags);
int32_t context = create.exec() == 0 ? create.result() : 0;
auto render = session.call("richmd", "RenderDocument", context, "##readme", "# Broker\n\n$E = mc^2$\n");
render.exec();
auto headings = session.call("richmd", "GetHeadingCount", context);
int count = headings.exec() == 0 ? headings.result() : 0;
session.call("richmd", "DestroyContext", context).exec();
```

Broker limits to keep in mind:

- `STR` arguments of a broker CALL are limited to 127 bytes, so markdown passed to
  `Render`/`RenderDocument` over the broker must fit in that limit (in-process calls have no such
  limit);
- `BUF` output arguments are not written back by the broker CALL channel: string-returning
  functions (`GetHeadingText`, `GetHeadingSlug`, `TakeLinkClick`, `TakeLog`, `GetVersion`) return
  empty strings over the broker; scalar getters (`GetHeadingCount`, `GetHeadingLevel`,
  `GetHeadingY`, `IsHeadingHidden`, `HasLatex`) work;
- LaTeX formulas and images work over the broker: the formula/image bitmaps are uploaded through
  the broker `INTERACT` channel (large texture payloads follow the interact struct in the shared
  block; broker shared block 8 MiB, protocol v3). See `tests/broker_smoke/main.cpp`.

## 2. How the tunnel is organised (IPLUGIN)

In `STATIC`/`SHARED` modes the header functions call the upstream `RichMd` API directly; this
section and the tunnel notes describe the `IPLUGIN` path.

- **No Dear ImGui source in the plugin.** The unmodified upstream sources (`rich_md.cpp`,
  `narrative_programming.cpp`, `internal/rich_md_renderer.cpp`, `internal/rich_md_search.cpp`, the
  Mermaid backend, `third_party/stb_image_impl.cpp`, `md4c`, and the LaTeX backend
  `backends/latex/rich_md_latex.cpp` + `internal/graphic_freetype.cpp`) are compiled against the
  host's Dear ImGui headers for types and enums only. `src/imgui_tunnel_shim.cpp` defines the
  `ImGui::` functions, `ImDrawList`/`ImDrawListSplitter` methods, fake `ImGuiContext` /
  `ImGuiWindow` / `ImFontAtlas` / `ImFontBaked` storage and the global `GImGui` pointer, forwarding
  every call to `distimgui_host_services::ui` (`distimgui_ui_tunnel`, version 6).
- **Frame state and fake windows.** Each rendering call snapshots the host frame state
  (`get_frame_state`: IO fields including config/backend flags, key shift, mouse, queued UTF-8
  text, active id, current/hovered window ids, window position/size/scroll/scroll-max/work rect and
  decoration sizes, clip rect, font metrics), copies the full host `ImGuiStyle` (`get_style`), and
  refreshes the fake current window after child windows, popups, tooltips and combos. Host windows
  are mapped by ID to fake `ImGuiWindow` objects; `g.FontStack` / `g.FontSizeBase` follow the host
  font size so the library's font-scale computation works.
- **Fonts.** The library decodes its embedded Roboto (regular/bold/italic/bold-italic) and
  Inconsolata fonts and calls `ImFontAtlas::AddFontFromMemoryTTF`; the shim calls
  `font_add_from_memory` (the host copies the bytes into its atlas) and returns a fake `ImFont*`
  mapped to the host font id. `PushFont(font, size)` / `PopFont` call `push_font_id` / `pop_font`;
  `ImFont::CalcTextSizeA` and `CalcWordWrapPosition` use `font_calc_text_size` /
  `font_calc_word_wrap_position`; `GetFontBaked()->Ascent` comes from `get_font_baked_ascent`.
  `MarkdownFontOptions::mergeFonts` is not merged (a merge source returns the base font).
- **Host state storage.** `ImGuiStorage` calls (`GetInt/SetInt/GetBool/SetBool/GetFloat/SetFloat`)
  forward to the host window's state storage (`state_get_*` / `state_set_*`), which keeps folded
  headings and `<details>` state across frames.
- **Widgets and drawing.** Child windows, popups, tooltips, combos, tab bars/items, tables,
  collapsing headers, selectables, groups/indent, buttons, checkboxes, text/links/tooltips, the
  find-bar `InputTextWithHint` (host-owned buffer), `button_behavior`, `item_add`, active-id
  helpers, `render_arrow`, `error_log`, polylines, filled polygons, ellipses, triangles, text with
  an explicit font, clip rects and draw channels are all executed by the host on its own Dear ImGui
  context and current window. No Dear ImGui state lives in the plugin.
- **Images and LaTeX.** Images decoded by the bundled `stb_image` and formula bitmaps rasterized
  by MicroTeX + FreeType are uploaded with the plugin's `HostServices::UploadRgba`, which calls
  `host->texture_create` and keeps the texture alive with a `shared_ptr` deleter calling
  `texture_destroy`. They are drawn with `ImGui::Image` → UI tunnel `image`, which resolves the host
  texture id to the host `ImTextureRef`.
- **LaTeX backend.** The pinned `pthom/MicroTeX` fork is built as a static library (typeface-only
  glyph rendering, no auto font find); `STATIC`/`SHARED` link FreeType dynamically while `IPLUGIN`
  links a bundled static FreeType copy. The Latin Modern Math `.clm1` metrics and `.otf` font are embedded gzipped assets;
  the upstream default `HostServices::RenderLatex` initializes MicroTeX from memory on the first
  formula. `MarkdownOptions::withLatex` is enabled by `ContextFlag_WithLatex`. Invalid formulas are
  caught by the upstream wrapper and shown as their source.
- **Broker.** In `distimgui_broker.exe` the broker's `distimgui_ui_tunnel` serializes all 195 UI
  calls as `UI_CALL` / `UI_REPLY` over the shared block (8 MiB, broker protocol v3); the host
  executes them on its own ImGui context. Text blobs for long strings and polygons travel in the
  variable-length part of the block. Clipboard and textures use the broker `INTERACT`
  channel.

## 3. API reference

All functions are in `namespace RichMd` and declared in `include/distimgui_richmd/richmd.hpp`. The
examples assume:

```cpp
int md = RichMd::CreateContextEx(RichMd::ContextFlag_WithLatex);  // >= 1 after plugin init
```

### 3.1 Context flags (`enum RichMd::ContextFlags`)

`CreateContextEx(int flags)` takes a bit mask of `MarkdownOptions` fields that are fixed when the
context is created:

| Flag | Value | Effect (upstream `MarkdownOptions`) |
|---|---|---|
| `ContextFlag_None` | `0` | default options |
| `ContextFlag_FoldableHeadings` | `1 << 0` | `foldableHeadings = true` (headings fold) |
| `ContextFlag_NoSelectableText` | `1 << 1` | `selectableText = false` |
| `ContextFlag_NoAutolinks` | `1 << 2` | `autolinks = false` (no bare URL/email links) |
| `ContextFlag_HardSoftBreaks` | `1 << 3` | `hardSoftBreaks = true` (newline = line break) |
| `ContextFlag_NoHighlight` | `1 << 4` | `highlight = false` (`==x==` not highlighted) |
| `ContextFlag_Subscripts` | `1 << 5` | `subscripts = true` (`~x~`) |
| `ContextFlag_Superscripts` | `1 << 6` | `superscripts = true` (`^x^`) |
| `ContextFlag_WithLatex` | `1 << 7` | `withLatex = true` (`$...$` and `$$...$$` formulas) |

### 3.2 Module and contexts

#### `const char* Module()`
Returns the tunnel module name `"richmd"`.

```cpp
const char* module = RichMd::Module();  // "richmd"
```

#### `int CreateContext()`
Creates a context with default options; returns its handle (`>= 1`), or `0` on failure.

```cpp
int md = RichMd::CreateContext();
```

#### `int CreateContextEx(int flags)`
Creates a context with the given `ContextFlags` bit mask; returns its handle or `0`.

```cpp
int md_latex = RichMd::CreateContextEx(RichMd::ContextFlag_WithLatex);
int md_folding = RichMd::CreateContextEx(RichMd::ContextFlag_FoldableHeadings | RichMd::ContextFlag_HardSoftBreaks);
int md_plain = RichMd::CreateContextEx(RichMd::ContextFlag_None);
```

#### `void DestroyContext(int context)`
Destroys the context and frees its caches and the host textures it uploaded. Invalid handles are
ignored.

```cpp
RichMd::DestroyContext(md);
md = 0;
```

### 3.3 Rendering

#### `bool Render(int context, const char* markdown)`
Renders a markdown string where it is called, every frame (common indentation is removed and
transclusions are resolved first, like upstream `RichMd::Render`). Returns `true` on success.

```cpp
// Inside ImGui::Begin("Doc") ... ImGui::End():
bool ok = RichMd::Render(md, "Some **markdown** text between other widgets.");
```

#### `bool RenderRaw(int context, const char* markdown)`
Renders a markdown string as is (no unindent, no transclusions).

```cpp
bool ok = RichMd::RenderRaw(md, "    indented code is kept as written");
```

#### `bool RenderDocument(int context, const char* id, const char* markdown)`
One-call document: creates an own scroll area with table of contents, search bar (Ctrl+F) and
folding if enabled, renders `markdown` and closes it. `id` is the document/child id (pass `""` for
`"##richmd"`). Returns `true` on success.

```cpp
const char* doc = "# Title\n\nSome **markdown** text.\n\n- item 1\n- item 2\n";
bool ok = RichMd::RenderDocument(md, "##readme", doc);
```

#### `bool BeginDocument(int context, const char* id)` / `void EndDocument(int context)`
Frame several renders and host widgets in one document with a shared scroll area, table of
contents and heading anchors. Both must be called in the same host frame, between them the host
may call `Render`/`RenderRaw` and its own widgets. Returns `true` from `BeginDocument` on success.

```cpp
RichMd::BeginDocument(md, "##manual");
RichMd::Render(md, "## First section\n\nMarkdown in the document.\n");
if (ImGui::Button("Host widget inside the document"))
{
    // ...
}
RichMd::Render(md, "## Second section\n\nMore markdown.\n");
RichMd::EndDocument(md);
```

#### `bool RenderFolding(int context, const char* id, const char* markdown, bool start_folded = false)`
Renders a folding text (folds to its first paragraph or to a `<!--more-->` line, with a link at
the end to toggle). `id` keeps its state in the current window; `start_folded` starts folded.
Returns whether the text is open.

```cpp
bool open = RichMd::RenderFolding(md, "##intro", "An introduction paragraph.\n\nMore details.", true);
if (open)
{
    // the folded text is expanded
}
```

#### `void ScrollToHeading(int context, const char* title_or_slug)`
Scrolls the current document to a heading given its title or its slug (`## The end` has the slug
`the-end`). Call it between `BeginDocument` and `EndDocument` (or inside the document frame).

```cpp
RichMd::BeginDocument(md, "##manual");
RichMd::ScrollToHeading(md, "second-section");  // or "Second section"
RichMd::Render(md, "## Second section\n\nText.\n");
RichMd::EndDocument(md);
```

### 3.4 Headings of the last render

After `Render`/`RenderDocument` the plugin exposes the headings of the last render (level, text,
slug, top position and whether a fold or collapsed `<details>` hides the heading).

#### `int GetHeadingCount(int context)`
Number of headings of the last render.

```cpp
int count = RichMd::GetHeadingCount(md);
```

#### `int GetHeadingLevel(int context, int index)`
Heading level `1..6` (0 when `index` is out of range).

```cpp
int level = RichMd::GetHeadingLevel(md, 0);
```

#### `float GetHeadingY(int context, int index)`
Heading top in the document's content coordinates (0 when out of range); useful to scroll a
sidebar or `SetScrollY`.

```cpp
float y = RichMd::GetHeadingY(md, 0);
```

#### `bool IsHeadingHidden(int context, int index)`
Whether the heading is inside a collapsed section or a fold.

```cpp
bool hidden = RichMd::IsHeadingHidden(md, 0);
```

#### `std::string GetHeadingText(int context, int index)`
Heading text without markup (empty when out of range).

```cpp
std::string title = RichMd::GetHeadingText(md, 0);
```

#### `std::string GetHeadingSlug(int context, int index)`
Heading anchor slug as generated by GitHub (`"Rich Markdown"` → `"rich-markdown"`).

```cpp
std::string slug = RichMd::GetHeadingSlug(md, 0);
```

#### Table of contents example

```cpp
for (int i = 0; i < RichMd::GetHeadingCount(md); i++)
{
    const int level = RichMd::GetHeadingLevel(md, i);
    const std::string text = RichMd::GetHeadingText(md, i);
    if (ImGui::Selectable(text.c_str()))
    {
        RichMd::ScrollToHeading(md, text.c_str());
    }
}
```

### 3.5 Options, links, log and assets

#### `void SetSelectableTextDefault(int context, bool selectable)`
Sets whether rendered text can be selected by the mouse by default (upstream
`RichMd::SetSelectableTextDefault`).

```cpp
RichMd::SetSelectableTextDefault(md, false);
RichMd::SetSelectableTextDefault(md, true);
```

#### `bool HasLatex(int context)`
Whether the LaTeX backend (MicroTeX + FreeType) is available in this plugin build. It is `true`
for DistImGuiRichMd; formulas are only rendered when the context was created with
`ContextFlag_WithLatex`.

```cpp
if (RichMd::HasLatex(md))
{
    // formulas are available for this context if it was created with ContextFlag_WithLatex
}
```

#### `void SetFoldableHeadings(int context, bool foldable)`
Sets whether headings fold for `RenderDocument`/`BeginDocument` on this context (maps to
`DocumentOptions::foldableHeadings`).

```cpp
RichMd::SetFoldableHeadings(md, true);
```

#### `std::string TakeLinkClick(int context)`
Returns a link URL clicked in the rendered text and clears it (empty when no link was clicked).
The plugin installs an `OnOpenLink` callback that records clicks instead of opening a browser, so
the host decides what to do with the URL.

```cpp
const std::string url = RichMd::TakeLinkClick(md);
if (!url.empty())
{
    OpenInBrowser(url);  // host's own policy
}
```

#### `std::string TakeLog(int context)`
Returns the last message logged by the library through `HostServices::Log` (missing assets,
warnings) and clears it.

```cpp
const std::string log = RichMd::TakeLog(md);
if (!log.empty())
{
    std::fprintf(stderr, "richmd: %s\n", log.c_str());
}
```

#### `void SetAssetsFolder(const char* folder)`
Sets the folder used by the default asset reader for files that are not embedded in the plugin
(fonts, images referenced by markdown). The embedded fonts, Latin Modern Math and broken-image
asset do not need a folder.

```cpp
RichMd::SetAssetsFolder("assets");
```

#### `std::string GetVersion()`
Returns the upstream `imgui_rich_md` version string (`"1.0.0"`).

```cpp
std::string version = RichMd::GetVersion();
std::printf("imgui_rich_md %s\n", version.c_str());
```

## 4. Complete host skeleton (IPLUGIN)

For STATIC/SHARED, omit the loader steps and call the same API directly after `Initialize()`.

```cpp
#include "distimgui_richmd/richmd.hpp"

#include "imgui.h"
#include "dist/distimgui_renderer_null.h"  // or a display module header
#include "host/distimgui_host.h"
#include "host/distimgui_host_services.h"
#include "host/distimgui_plugin.h"
#include "loader/distimgui_loader.h"
#include "renderer/distimgui_renderer_caps.h"

const char* kDocument =
    "# imgui_rich_md\n"
    "\n"
    "Some **bold** and *italic* text with a [link](https://example.com).\n"
    "\n"
    "## Math\n"
    "\n"
    "Inline $E = mc^2$ and display:\n"
    "\n"
    "$$\\int_0^1 x^2\\,dx = \\frac{1}{3}$$\n"
    "\n"
    "## Table\n"
    "\n"
    "| Name | Value |\n"
    "|------|-------|\n"
    "| one  | 1     |\n";

struct App
{
    distimgui_plugin_handle* plugin = nullptr;
    int context = 0;
    bool show_toc = true;
    bool foldable = false;
};

void HostUi(App& app)
{
    ImGui::SetNextWindowSize(ImVec2(1000.0f, 720.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Rich markdown");

    if (ImGui::Button(app.foldable ? "Foldable headings: on" : "Foldable headings: off"))
    {
        app.foldable = !app.foldable;
        RichMd::SetFoldableHeadings(app.context, app.foldable);
    }
    ImGui::SameLine();
    if (ImGui::Button(app.show_toc ? "Hide headings" : "Show headings"))
        app.show_toc = !app.show_toc;
    ImGui::SameLine();
    ImGui::Text("headings: %d, LaTeX: %s", RichMd::GetHeadingCount(app.context),
                RichMd::HasLatex(app.context) ? "yes" : "no");

    if (app.show_toc)
    {
        for (int i = 0; i < RichMd::GetHeadingCount(app.context); i++)
        {
            const std::string text = RichMd::GetHeadingText(app.context, i);
            if (ImGui::SmallButton(text.c_str()))
                RichMd::ScrollToHeading(app.context, text.c_str());
        }
        ImGui::Separator();
    }

    RichMd::RenderDocument(app.context, "##demo", kDocument);

    const std::string url = RichMd::TakeLinkClick(app.context);
    if (!url.empty())
        std::printf("link clicked: %s\n", url.c_str());
    const std::string log = RichMd::TakeLog(app.context);
    if (!log.empty())
        std::printf("richmd log: %s\n", log.c_str());

    ImGui::End();
}

int main(int argc, char** argv)
{
    const char* plugin_path = argc > 1 ? argv[1] : "libdistimgui_richmd_iplugin.dll";

    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().DisplaySize = ImVec2(1280.0f, 800.0f);
    ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
    ImGui::GetIO().Fonts->AddFontDefault();
    distimgui_null_init();

    distimgui_render_caps caps = {};
    distimgui_renderer_caps(&caps);
    distimgui_host_services_set_render_caps(&caps);

    App app;
    app.plugin = distimgui_loader_plugin_open(plugin_path);
    if (app.plugin == nullptr)
        return 1;
    const char* reason = nullptr;
    if (distimgui_loader_plugin_init(app.plugin, distimgui_host_services_instance(), &reason) != DISTIMGUI_PLUGIN_OK)
        return 2;

    app.context = RichMd::CreateContextEx(RichMd::ContextFlag_WithLatex);
    if (app.context < 1)
        return 3;

    for (int frame = 0; frame < 3; frame++)
    {
        distimgui_null_new_frame();
        ImGui::NewFrame();
        HostUi(app);
        ImGui::Render();
        distimgui_null_render_draw_data(ImGui::GetDrawData());
        distimgui_host_services_poll();
    }

    RichMd::DestroyContext(app.context);
    distimgui_loader_plugin_shutdown(app.plugin);
    distimgui_loader_plugin_close(app.plugin);
    distimgui_null_shutdown();
    ImGui::DestroyContext();
    return 0;
}
```

With a display module use `distimgui_display_run(display, ui_callback, user)`; see
`examples/viewer_demo/main.cpp`.

## 5. Limits and notes

- **Backends not compiled.** The code-editor backend (ImGuiColorTextEdit highlighting) and URL
  image download (libcurl) are not built: code blocks are plain monospaced text with a copy button,
  URL images are shown as broken.
- **LaTeX option.** Formulas require `ContextFlag_WithLatex` when the context is created (upstream
  `MarkdownOptions::withLatex` defaults to off). Invalid formulas fall back to their source text.
  The `IPLUGIN` library embeds FreeType statically, so no FreeType runtime DLL is needed.
- **Font merging.** `MarkdownFontOptions::mergeFonts` is not merged into the host font: a merge
  source returns the base font (the host can merge its own fonts into its atlas).
- **InputText callbacks.** `InputTextWithHint` callbacks (`CallbackHistory`, `CallbackAlways`) are
  not invoked; the find-bar field is edited in a host-owned buffer, the previous/next buttons and
  match list work, the arrow-key history shortcut inside the field does not.
- **Broker limits.** In broker mode `text_unformatted` (used by `Text`/`TextUnformatted`) is
  limited to 511 bytes per call, `InputText` results to 4095 bytes, broker CALL `STR` arguments to
  127 bytes (markdown passed through the broker must fit), and `BUF` output strings are not written
  back by the broker CALL channel. In-process calls have none of these limits except the
  `text_unformatted` fixed text field of the UI tunnel (long paragraphs are drawn with
  `draw_text_font`/blob paths, wrapped text with `text_wrapped`).
- **Pinned module.** The plugin DLL stays mapped until process exit because of the upstream
  `std::atexit` MicroTeX teardown handler; closing it frees plugin state and textures but not the
  module image.
- **Headers must match.** The plugin compiles against the host's installed Dear ImGui headers; the
  host and plugin must use the same Dear ImGui version.


## 6. Runner, screenshots and calling without this header

- `distimgui::Runner` (the distimgui SDK header `sdk/distimgui_runner.hpp`) creates the window,
  loads/unloads this plugin DLL (`LoadPlugin`/`UnloadPlugin`), switches visual backends
  (`RequestBackend`) and font rasterizers (`RequestFontDriver`), runs the frame loop
  (`Run` or `BeginFrame`/`EndFrame`) and saves BMP/RGBA screenshots
  (`RequestScreenshot`/`LastScreenshot`).
- Without including this header, the host can call the plugin through the widget tunnel module
  `richmd` using `distimgui::client::Call` (SDK header `sdk/distimgui_client.hpp`) and discover
  function signatures from the manifest using `distimgui::manifest::Document`
  (`sdk/distimgui_manifest.hpp`).
- In IPLUGIN mode the plugin's upstream `ImGui::` calls are implemented by
  `src/imgui_tunnel_shim.cpp`; it snapshots the host frame state and mirrors layout state read by
  upstream code (for example `ImGuiWindow::DC.IsSameLine`), so direct (STATIC/SHARED) and isolated
  rendering match.
