# DistImGuiRichMd

[imgui_rich_md](https://github.com/pthom/imgui_rich_md) as a **distimgui** widget plugin. Rich
Markdown (selectable text, headings, tables, code blocks, images, admonitions, Mermaid diagrams and
LaTeX formulas through MicroTeX + FreeType) renders inside host Dear ImGui windows.

Upstream sources are downloaded unmodified at configure time from pinned commits:

- `imgui_rich_md`: `933764299f0231931f676fa546d889f1135f763b` (MIT);
- `md4c`: `f9e5eb232b95b737373ae706648cb75bd259ed1a` (MIT);
- `MicroTeX` (pthom fork): `9db45fc428fb6535c7af3d0387a3499fcd23b146` (MIT);
- `STATIC`/`SHARED` locate FreeType with `find_package(Freetype)` and link it dynamically;
  `IPLUGIN` downloads a pinned FreeType source and links a private static PIC copy with image and
  compression helpers disabled, so the isolated library has no external FreeType dependency.

## Three modes, one header

| Mode | Option | Output | How it draws |
|---|---|---|---|
| Static | `STATIC` | `libdistimgui_richmd_static.a` | calls the host Dear ImGui directly |
| Shared | `SHARED` | `libdistimgui_richmd_shared.dll` + import lib | calls the host shared runtime directly |
| Isolated | `IPLUGIN` | `libdistimgui_richmd_iplugin.dll` | isolated C ABI + host services 5..5 + UI tunnel v6 |

All options default to `ON`; enabled modes build together with distinct names. The single public
header `include/distimgui_richmd/richmd.hpp` selects its implementation with:

- `DISTIMGUIRICHMD_STATIC` / `DISTIMGUIRICHMD_SHARED`: direct linked calls (library mandatory);
- `DISTIMGUIRICHMD_IPLUGIN` (default when no macro is defined): tunnel calls, no-ops/defaults when
  the plugin is not loaded.

Every mode provides `Available()`, `Initialize()` and `Shutdown()`. In `STATIC`/`SHARED`
`Available()` is true and `Initialize()` registers the `richmd` tunnel table idempotently for
Lua/IPLUGIN-style dispatch; the direct wrappers call the linked upstream `RichMd` functions
directly and do not use the tunnel. In `IPLUGIN`, `Available()` checks that the `richmd` module is
loaded and `Initialize()` returns `Available()`; `Shutdown()` is a no-op.

In `STATIC`/`SHARED` the original upstream API is available as well. The unmodified public headers
are installed under `include/imgui_rich_md/` (`rich_md.h`, `rich_md_host.h`,
`narrative_programming.h`, `backends/`, `internal/`) and the plugin target propagates `include/`
and `include/imgui_rich_md/`. Consumers can include `"imgui_rich_md/rich_md.h"` (or `"rich_md.h"`)
and use `RichMd::CreateContext`, `RichMd::Render`, ... directly. Upstream documentation:
[imgui_rich_md README](https://github.com/pthom/imgui_rich_md/blob/main/README.md) and
[docs](https://github.com/pthom/imgui_rich_md/tree/main/docs). Upstream also uses the namespace
`RichMd`, so keep upstream-API translation units separate from translation units that include the
wrapper header. Upstream headers are only installed when `STATIC` or `SHARED` is enabled.

The namespace `RichMd` exposes free functions: `CreateContext`, `CreateContextEx`
(`ContextFlag_WithLatex`), `DestroyContext`, `Render`, `RenderRaw`, `RenderDocument`,
`BeginDocument`/`EndDocument`, `RenderFolding`, `ScrollToHeading`, heading getters, `HasLatex`,
`TakeLinkClick`, `TakeLog`, `SetAssetsFolder`, `GetVersion`. Contexts are opaque integer handles.

In STATIC/SHARED the unmodified upstream code calls the host Dear ImGui runtime directly (fonts are
added to the host atlas and textures are registered through Dear ImGui's texture system), the
wrapper functions call it directly through `src/direct.cpp` without tunnel serialization, and the
shared library exports the upstream symbols for original-API consumers. In IPLUGIN
`src/imgui_tunnel_shim.cpp` forwards all Dear ImGui calls through `distimgui_ui_tunnel` (host
services range 5..5, UI tunnel v6), fonts are added to the host atlas and images/formula bitmaps are
uploaded as host textures. Frame and current-window semantics are the same in all modes.

## Requirements and building

- An installed distimgui package (`SINGLE_SHARED` + `OPENGL3_GLFW` + `IPLUGIN_SUPPORT=ON` is the
  reference).
- MinGW-w64 GCC/Clang on Windows or GCC/Clang on Linux, CMake 3.20+, Ninja, FreeType development
  files (needed at configure time and for `STATIC`/`SHARED`; `IPLUGIN` embeds its own static copy).
- Network access at configure time, or local source directories (see below).

```sh
cmake -S . -B build -G Ninja -DDistImgui_DIR=<prefix>/lib/cmake/DistImgui
cmake --build build
ctest --test-dir build --output-on-failure
```

Options: `-DSTATIC=ON|OFF`, `-DSHARED=ON|OFF`, `-DIPLUGIN=ON|OFF`,
`-DDISTRICHMD_BUILD_TESTS=ON|OFF`, `-DDISTRICHMD_BUILD_EXAMPLES=ON|OFF`. Configure validates host
packing, compiler/ABI and `IPLUGIN_SUPPORT`.

Local sources:

```sh
cmake -S . -B build -G Ninja -DDistImgui_DIR=<prefix>/lib/cmake/DistImgui \
  -DDISTRICHMD_SOURCE_DIR=<dir containing imgui_rich_md/rich_md.h> \
  -DDISTRICHMD_MD4C_SOURCE_DIR=<dir containing src/md4c.c> \
  -DDISTRICHMD_MICROTEX_DIR=<dir containing lib/microtex.h>
```

Demos are `richmd_demo_static`, `richmd_demo_shared`, `richmd_demo_iplugin`.

## Consuming from CMake

```cmake
find_package(DistImgui CONFIG REQUIRED)
find_package(DistImGuiRichMd CONFIG REQUIRED)
target_link_libraries(app PRIVATE DistImGuiRichMd::plugin_static) # or plugin_shared / plugin_iplugin
```

The target propagates `DISTIMGUIRICHMD_STATIC` / `_SHARED` / `_IPLUGIN`. IPLUGIN is loaded with
`distimgui_loader_plugin_init()` (the plugin declares host services range 5..5 and requires UI
tunnel v6; current host services v7 is append-only compatible).

## Tests

| Test | What it checks |
|---|---|
| `richmd_smoke_static`, `richmd_smoke_shared`, `richmd_smoke_iplugin` | version, `CreateContextEx(ContextFlag_WithLatex)`, `HasLatex`, rendering, Roboto/Inconsolata fonts in the host atlas, image and LaTeX formula host textures, headings, stable geometry; IPLUGIN also checks manifest and service range |
| `richmd_no_host_imports` | the IPLUGIN DLL imports no `imgui`/`dist_imgui` symbol |
| `richmd_broker` | IPLUGIN plugin runs in `distimgui_broker.exe` over shared memory (Windows) |
| `richmd_mode_parity` | all built modes produce the same functional signature and the exact geometry hash (direct and IPLUGIN rendering match) |

The complete usage guide is in [`doc/usage.md`](doc/usage.md).

## Not included / limitations

- The code-editor and URL-download backends are not compiled: code blocks are plain monospaced text
  with a copy button, URL images are shown as broken.
- LaTeX formulas require `ContextFlag_WithLatex`; invalid formulas fall back to their source.
- `MarkdownFontOptions::mergeFonts` returns the base font.
- `InputTextWithHint` callbacks are not invoked (find bar edits a host buffer; previous/next and
  matches work, arrow-key history does not).
- In the broker process (IPLUGIN), `text_unformatted` is limited to 511 bytes per call and
  `InputText` results to 4095 bytes.
- In IPLUGIN the plugin module is pinned in Windows memory because the LaTeX wrapper registers a
  process-exit handler; closing it unloads state but not code.

## Licenses

The wrapper is MIT (see `LICENSE`). Upstream components keep their licenses: imgui_rich_md (MIT),
md4c (MIT), MicroTeX (MIT), FreeType (FreeType License / GPLv2), stb_image (public domain / MIT),
Roboto (Apache 2.0), Inconsolata (OFL), Latin Modern Math (GUST Font License). See
`THIRD_PARTY_LICENSES.md` in the upstream archive.


## Runner, screenshots and calls without the plugin header

The host can manage the window, visual/font drivers, plugin lifetime and screenshots through
`distimgui::Runner` (`include/sdk/distimgui_runner.hpp`):

```cpp
distimgui::RunnerParams params;       // empty backend: first registered (DX11_WIN32 on Windows, OPENGL3_GLFW on Linux)
params.font_driver = "stb_truetype";   // or "freetype"
params.show_gui = [&] {
    if (ImGui::Button("Screenshot")) runner.RequestScreenshot("shot.bmp");
    // ... draw the plugin window through the plugin's public API ...
};
distimgui::Runner runner(params);
runner.Initialize();
runner.LoadPlugin("libdistimgui_<name>_iplugin.dll");
// runner.RequestBackend("DX11_WIN32"); runner.RequestFontDriver("freetype");
runner.Run();
```

Screenshots use `distimgui_display_screenshot(display, path)` / `LastScreenshot` (BMP file or RGBA
buffer) and work on both OpenGL and Direct3D 11 backends.

Without including the plugin header, the host calls plugin functions by name through the widget
tunnel with `distimgui::client::Call` (`include/sdk/distimgui_client.hpp`). In `STATIC`/`SHARED`
the same interface works after `RichMd::Initialize()` registers the tunnel table; in `IPLUGIN` the
loader installs the backend and the JSON manifest can additionally be inspected with
`distimgui::manifest::Document` (`distimgui_manifest.hpp`):

```cpp
distimgui::client::Call call("<module>", "<Function>");
call.i(&handle).str("argument");
int result = 0;
if (call.exec(&result) != DISTIMGUI_CALL_OK) { /* call.error() */ }
```

The [distimgui](https://github.com/Murlokotom/distimgui) host documentation describes the
plugin-side UI tunnel shim and the Runner/display/screenshot helpers.

## Releases

Version tags (`v<version>`) trigger the GitHub Actions release workflow. Each release attaches:

- source archives (`-source.zip` and `-source.tar.gz`);
- isolated-module archives for Windows x64 (`.zip`) and Linux x64 (`.tar.gz`) containing the
  `IPLUGIN` library, the public header, `LICENSE` and `README.md`.

The `IPLUGIN` library statically includes the C/C++ runtime, bundled helper libraries, MicroTeX and
FreeType; on Windows it imports only Windows system DLLs, and on Linux it depends only on the
standard system C/math runtime. `STATIC`/`SHARED` use the host's compiler, shared CRT, ABI and Dear
ImGui headers and link FreeType dynamically.

## Acknowledgements

- [imgui_rich_md](https://github.com/pthom/imgui_rich_md) — the upstream rich Markdown renderer and
  its [documentation](https://github.com/pthom/imgui_rich_md/tree/main/docs).
- [md4c](https://github.com/mity/md4c) — the Markdown parser used by imgui_rich_md.
- [MicroTeX](https://github.com/pthom/MicroTeX) — the LaTeX typesetting library used for formulas.
- [FreeType](https://github.com/freetype/freetype) — glyph rasterization.
- [stb](https://github.com/nothings/stb) — image decoding and zlib decompression helpers.
- [Dear ImGui](https://github.com/ocornut/imgui) — the UI library used by the renderer and host.
- [distimgui](https://github.com/Murlokotom/distimgui) — the host runtime, plugin infrastructure
  and helper library this project is built for.
