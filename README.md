# DistImGuiRichMd

[imgui_rich_md](https://github.com/pthom/imgui_rich_md) as an isolated **distimgui** widget plugin.
Rich Markdown rendered inside Dear ImGui windows (selectable text, headings, tables, code blocks,
images, admonitions, Mermaid diagrams) runs in a separate plugin DLL and talks to the host only
through the distimgui C ABI and the host UI tunnel.

- Upstream `imgui_rich_md` is downloaded unmodified at configure time from the pinned commit
  `933764299f0231931f676fa546d889f1135f763b` (MIT).
- `md4c` is downloaded unmodified from the pinned commit `f9e5eb232b95b737373ae706648cb75bd259ed1a`
  (MIT).
- The plugin compiles the upstream sources against the host's Dear ImGui headers for **types and
  enums only**; no Dear ImGui source is compiled into or linked by the plugin. Every Dear ImGui call
  goes through `distimgui_ui_tunnel` (host services version 5, UI tunnel version 4).
- Markdown fonts are registered in the host's font atlas; images decoded by the library are
  uploaded as host textures (`texture_create`). The fonts and the broken-image asset are embedded in
  the plugin (gzipped, inflated by the bundled `stb_image`).
- The plugin exports only `distimgui_plugin_export_v1` and depends on no distimgui or Dear ImGui DLL.

## Requirements

- A distimgui installation built with host services v5 and **UI tunnel v4** (distimgui 0.3
  groundwork or newer). The plugin refuses older hosts with `DISTIMGUI_PLUGIN_UNSUPPORTED`.
- MinGW-w64 GCC/Clang, CMake 3.20+, Ninja. Network access at configure time (or the source
  directories passed explicitly, see below).

## Build and test

```sh
cmake -S . -B build -G Ninja -DDistImgui_DIR=<prefix>/lib/cmake/DistImgui
cmake --build build
ctest --test-dir build --output-on-failure
```

The tests load the plugin into a host that links Dear ImGui with the null renderer:

| Test | What it checks |
|---|---|
| `richmd_smoke` | manifest and service range, `RenderDocument`/`Render`/`RenderFolding`, Roboto/Inconsolata fonts present in the host atlas, the markdown image uploaded as a host texture, headings (level/text/slug/y), stable geometry |
| `richmd_no_host_imports` | the DLL does not depend on `imgui` or `dist_imgui` |
| `richmd_broker` | the same plugin runs in `distimgui_broker.exe`: `RenderDocument`, headings and `DestroyContext` work over the broker CALL channel and the UI tunnel over IPC |

To use local copies of the upstream sources instead of downloading:

```sh
cmake -S . -B build -G Ninja -DDistImgui_DIR=<prefix>/lib/cmake/DistImgui \
  -DDISTRICHMD_SOURCE_DIR=<dir containing imgui_rich_md/rich_md.h> \
  -DDISTRICHMD_MD4C_SOURCE_DIR=<dir containing src/md4c.c>
```

## Usage

```cpp
#include "distimgui_richmd/richmd.hpp"

// load and initialise the plugin with the distimgui loader as usual
int md = RichMd::CreateContext();

// every frame, inside an open host window:
RichMd::RenderDocument(md, "##readme", "# Hello\n\nSome **markdown** text.");

// or, for markdown placed between other widgets:
RichMd::Render(md, "Some *markdown* text.");

// headings of the last render (for a table of contents):
for (int i = 0; i < RichMd::GetHeadingCount(md); i++)
    ImGui::Text("%d %s (#%s)", RichMd::GetHeadingLevel(md, i), RichMd::GetHeadingText(md, i).c_str(),
                RichMd::GetHeadingSlug(md, i).c_str());

std::string link = RichMd::TakeLinkClick(md);  // empty when no link was clicked
RichMd::DestroyContext(md);
```

The full API is in [`include/distimgui_richmd/richmd.hpp`](include/distimgui_richmd/richmd.hpp):

- contexts: `CreateContext`, `CreateContextEx` (option flags), `DestroyContext`;
- rendering: `Render`, `RenderRaw`, `RenderDocument`, `BeginDocument`/`EndDocument`,
  `RenderFolding`, `ScrollToHeading`;
- headings: `GetHeadingCount`, `GetHeadingLevel`, `GetHeadingY`, `IsHeadingHidden`,
  `GetHeadingText`, `GetHeadingSlug`;
- options and callbacks: `SetSelectableTextDefault`, `SetFoldableHeadings`, `TakeLinkClick`,
  `TakeLog`, `SetAssetsFolder`, `GetVersion`.

The interactive demo is built with the examples (`richmd_demo <plugin.dll>`); it uses the
`glfw_gl3` display module and shows the document with a heading sidebar.

## Not included / limitations

- The LaTeX (MicroTeX + FreeType), code-editor (ImGuiColorTextEdit) and URL-download (libcurl)
  backends are not compiled: formulas are shown as their source, code blocks are plain monospaced
  text with a copy button, URL images are shown as broken.
- `MarkdownFontOptions::mergeFonts` is not merged into a font in the host atlas: a merge source
  returns the base font (the host can merge its own fonts into its atlas).
- `InputTextWithHint` callbacks (`CallbackHistory`, `CallbackAlways`) are not invoked: the find bar
  text is edited in a host-owned buffer; the previous/next buttons and matches list work, the
  arrow-key history shortcut inside the field does not.
- In the broker process, `text_unformatted` (used by `Text`/`TextUnformatted`) is limited to 511
  bytes per call; wrapped text, disabled text, tooltips and draw-list text with an explicit font
  use the blob channel and are not truncated. `InputText` results are limited to 4095 bytes.
- The plugin reads the host frame state and style on every plugin call; it does not keep a Dear
  ImGui context of its own.

## Licenses

The wrapper code in this repository is MIT (see `LICENSE`). The downloaded upstream sources keep
their own licenses: imgui_rich_md (MIT, Copyright Pascal Thomet; renderer originally by Dmitry
Mekhontsev), md4c (MIT, Martin Mitáš), stb_image (public domain / MIT, Sean Barrett), Roboto
(Apache 2.0), Inconsolata (OFL). See `THIRD_PARTY_LICENSES.md` in the upstream archive for details.
