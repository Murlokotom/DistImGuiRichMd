// Host side of the imgui_rich_md plugin test.
//
// The host links Dear ImGui (null renderer) and distimgui, loads the isolated plugin and uses only
// the free functions from distimgui_richmd/richmd.hpp. The host never sees RichMd::Context or the
// renderer.

#include "distimgui_richmd/richmd.hpp"

#include "imgui.h"

#if defined(DISTIMGUIRICHMD_STATIC) || defined(DISTIMGUIRICHMD_SHARED)
#define RICHMD_TEST_DIRECT 1
#endif

#include "dist/distimgui_renderer_null.h"
#include "tunnel/distimgui_tunnel.h"
#if !defined(RICHMD_TEST_DIRECT)
#include "host/distimgui_host.h"
#include "host/distimgui_host_services.h"
#include "host/distimgui_plugin.h"
#include "host/distimgui_ui_tunnel.h"
#include "loader/distimgui_loader.h"
#include "renderer/distimgui_renderer_caps.h"
#include "sdk/distimgui_manifest.hpp"
#endif

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace
{
int g_failures = 0;

#define CHECK(condition, what)                                                   \
    do                                                                           \
    {                                                                            \
        if (!(condition))                                                        \
        {                                                                        \
            std::fprintf(stderr, "FAIL %s (%s:%d)\n", what, __FILE__, __LINE__); \
            g_failures++;                                                        \
        }                                                                        \
    } while (0)

uint32_t HashGeometry(ImDrawData* draw_data)
{
    uint32_t hash = 2166136261u;
    const int lists = draw_data->CmdLists.Size;
    hash = (hash ^ static_cast<uint32_t>(lists)) * 16777619u;
    for (int list_index = 0; list_index < lists; list_index++)
    {
        const ImDrawList* list = draw_data->CmdLists[list_index];
        for (int vertex_index = 0; vertex_index < list->VtxBuffer.Size; vertex_index++)
        {
            const ImDrawVert& vertex = list->VtxBuffer[vertex_index];
            const float values[4] = {vertex.pos.x, vertex.pos.y, vertex.uv.x, vertex.uv.y};
            const unsigned char* bytes = reinterpret_cast<const unsigned char*>(values);
            for (size_t i = 0; i < sizeof(values); i++)
            {
                hash = (hash ^ bytes[i]) * 16777619u;
            }
            hash = (hash ^ vertex.col) * 16777619u;
        }
        for (int index_index = 0; index_index < list->IdxBuffer.Size; index_index++)
        {
            hash = (hash ^ static_cast<uint16_t>(list->IdxBuffer[index_index])) * 16777619u;
        }
        for (int command_index = 0; command_index < list->CmdBuffer.Size; command_index++)
        {
            hash = (hash ^ list->CmdBuffer[command_index].ElemCount) * 16777619u;
        }
    }
    return hash;
}

struct FrameResult
{
    ImDrawData* draw_data = nullptr;
    uint32_t hash = 0;
    bool shown = false;
    int vertices = 0;
};

const char* kDocument = "# Rich Markdown\n"
                        "\n"
                        "Some **bold**, *italic*, `inline code` and a [link](https://example.com/page).\n"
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
                        "| one  | 1     |\n"
                        "| two  | 2     |\n"
                        "\n"
                        "## Code\n"
                        "\n"
                        "```cpp\n"
                        "int answer = 42;\n"
                        "```\n"
                        "\n"
                        "## Diagram\n"
                        "\n"
                        "```mermaid\n"
                        "flowchart LR\n"
                        "  A[Start] --> B[End]\n"
                        "```\n"
                        "\n"
                        "## Image\n"
                        "\n"
                        "![broken](images/markdown_broken_image.png)\n";

FrameResult RunFrame(int context, int frame)
{
    distimgui_null_new_frame();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(900.0f, 900.0f), ImGuiCond_Always);
    ImGui::Begin("richmd host");
    FrameResult result;
    result.shown = RichMd::RenderDocument(context, "##readme", kDocument);
    if (frame == 0)
    {
        CHECK(RichMd::Render(context, "Inline **markdown** paragraph."), "Render succeeds");
        CHECK(RichMd::RenderFolding(context, "##fold", "A foldable text with a first paragraph.\n\nSecond paragraph."), "RenderFolding succeeds");
    }
    ImGui::End();
    ImGui::Render();
    ImDrawData* draw_data = ImGui::GetDrawData();
    distimgui_null_render_draw_data(draw_data);
#if !defined(RICHMD_TEST_DIRECT)
    distimgui_host_services_poll();
#endif
    result.draw_data = draw_data;
    result.hash = HashGeometry(draw_data);
    result.vertices = draw_data->TotalVtxCount;
    return result;
}

bool HostAtlasHasFont(const char* name)
{
    const ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    for (int i = 0; i < atlas->Fonts.Size; i++)
    {
        const ImFont* font = atlas->Fonts[i];
        if (font != nullptr && std::strstr(font->GetDebugName(), name) != nullptr)
        {
            return true;
        }
    }
    return false;
}
}  // namespace

int main(int argc, char** argv)
{
#if !defined(RICHMD_TEST_DIRECT)
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: richmd_smoke_test <path-to-plugin>\n");
        return 2;
    }
#else
    (void)argc;
    (void)argv;
#endif

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800.0f, 600.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.Fonts->AddFontDefault();
    io.AddMousePosEvent(-3.402823466e+38F, -3.402823466e+38F);
    distimgui_null_init();

#if defined(RICHMD_TEST_DIRECT)
    CHECK(RichMd::Available(), "direct plugin is available");
    CHECK(RichMd::Initialize(), "direct plugin initialize registers the tunnel table");
    {
        char buffer[64] = {};
        distimgui_arg arg = {};
        arg.kind = DISTIMGUI_ARG_BUF;
        arg.value = buffer;
        arg.capacity = sizeof(buffer);
        int result = 0;
        CHECK(distimgui_tunnel_dispatch("richmd", "GetVersion", &arg, 1u, &result) == DISTIMGUI_CALL_OK && std::strcmp(buffer, "1.0.0") == 0,
              "direct Initialize registers the richmd tunnel table");
    }
#else
    distimgui_render_caps caps = {};
    CHECK(distimgui_renderer_caps(&caps) == 0, "null renderer reports its caps");
    distimgui_host_services_set_render_caps(&caps);
    const distimgui_host_services* services = distimgui_host_services_instance();
    CHECK(services->ui != nullptr && services->ui->version == DISTIMGUI_UI_TUNNEL_VERSION, "UI tunnel version");
    CHECK(services->ui->version >= 4u, "UI tunnel version 4 or newer");

    distimgui_plugin_handle* plugin = distimgui_loader_plugin_open(argv[1]);
    CHECK(plugin != nullptr, distimgui_loader_error());
    if (plugin == nullptr)
    {
        std::fprintf(stderr, "cannot open %s: %s\n", argv[1], distimgui_loader_error());
        return 1;
    }
    const distimgui_plugin_info* info = distimgui_loader_plugin_info(plugin);
    CHECK(info != nullptr && std::strcmp(info->module_id, "richmd") == 0, "module id from the descriptor");
    std::printf(
        "plugin: %s %s (%s), services %u..%u\n", info->module_id, info->module_version, info->compiler, info->services_min, info->services_max);

    const char* manifest_text = distimgui_loader_plugin_manifest(plugin);
    distimgui::manifest::Document document;
    std::string parse_error;
    CHECK(distimgui::manifest::parse(manifest_text, document, &parse_error), parse_error.c_str());
    CHECK(document.module_id == "richmd", "manifest module id");
    CHECK(document.services_min == 5 && document.services_max == 5, "manifest service range");
    CHECK(document.find("richmd", "RenderDocument") != nullptr, "manifest lists RenderDocument");
    CHECK(document.find("richmd", "CreateContext") != nullptr, "manifest lists CreateContext");
    std::printf(
        "manifest: %u bytes, %u widgets\n", static_cast<unsigned>(std::strlen(manifest_text)), static_cast<unsigned>(document.widgets.size()));

    const char* reason = nullptr;
    int32_t code = distimgui_loader_plugin_init(plugin, services, &reason);
    CHECK(code == DISTIMGUI_PLUGIN_OK, reason != nullptr && reason[0] != '\0' ? reason : "plugin init");
    if (code != DISTIMGUI_PLUGIN_OK)
    {
        return 1;
    }
    CHECK(RichMd::Available(), "isolated plugin is loaded and available");
    CHECK(RichMd::Initialize(), "isolated plugin initialize succeeds");
#endif
    std::printf("library version: %s\n", RichMd::GetVersion().c_str());
    CHECK(RichMd::GetVersion() == "1.0.0", "imgui_rich_md version");

    const int context = RichMd::CreateContextEx(RichMd::ContextFlag_WithLatex);
    CHECK(context >= 1, "CreateContextEx returns a handle");
    CHECK(RichMd::HasLatex(context), "LaTeX backend (MicroTeX + FreeType) is available");

    FrameResult frames[4];
    for (int frame = 0; frame < 4; frame++)
    {
        frames[frame] = RunFrame(context, frame);
        CHECK(frames[frame].shown, "RenderDocument succeeds");
        CHECK(frames[frame].vertices > 0, "the document produces draw geometry");
    }
    std::printf("frame: hash %08x, vertices %d\n", frames[3].hash, frames[3].vertices);

    CHECK(HostAtlasHasFont("Roboto-Regular"), "Roboto-Regular is registered in the host atlas");
    CHECK(HostAtlasHasFont("Roboto-Bold"), "Roboto-Bold is registered in the host atlas");
    CHECK(HostAtlasHasFont("Inconsolata"), "Inconsolata is registered in the host atlas");
    const int host_texture_count = ImGui::GetPlatformIO().Textures.Size;
    std::printf("host textures: %d\n", host_texture_count);
    CHECK(host_texture_count >= 2, "the markdown image was uploaded as a host texture");
    CHECK(host_texture_count >= 4, "the LaTeX formulas were rasterized and uploaded as host textures");

    const int heading_count = RichMd::GetHeadingCount(context);
    CHECK(heading_count == 6, "six headings in the document");
    if (heading_count >= 6)
    {
        CHECK(RichMd::GetHeadingLevel(context, 0) == 1, "first heading is level 1");
        CHECK(RichMd::GetHeadingText(context, 0) == "Rich Markdown", "first heading text");
        CHECK(RichMd::GetHeadingSlug(context, 0) == "rich-markdown", "first heading slug");
        CHECK(RichMd::GetHeadingLevel(context, 1) == 2, "second heading is level 2");
        CHECK(RichMd::GetHeadingText(context, 1) == "Math", "second heading text");
        CHECK(RichMd::GetHeadingSlug(context, 1) == "math", "second heading slug");
        CHECK(RichMd::GetHeadingText(context, 2) == "Table", "third heading text");
        CHECK(RichMd::GetHeadingSlug(context, 2) == "table", "third heading slug");
        CHECK(RichMd::GetHeadingText(context, 4) == "Diagram", "fifth heading text");
        CHECK(RichMd::GetHeadingText(context, 5) == "Image", "sixth heading text");
        CHECK(RichMd::GetHeadingSlug(context, 5) == "image", "sixth heading slug");
        CHECK(RichMd::GetHeadingY(context, 0) >= 0.0f, "heading position");
    }
    CHECK(RichMd::GetHeadingLevel(context, 99) == 0, "out-of-range heading level is 0");
    CHECK(RichMd::GetHeadingText(context, 99).empty(), "out-of-range heading text is empty");

    const std::string log = RichMd::TakeLog(context);
    CHECK(log.empty() || log.find("not found") == std::string::npos, "no missing asset was logged");
    CHECK(log.find("LaTeX font assets not found") == std::string::npos, "LaTeX fonts were embedded and loaded");
    if (!log.empty())
    {
        std::printf("log: %s\n", log.c_str());
    }

    RichMd::SetFoldableHeadings(context, true);
    FrameResult folded = RunFrame(context, 5);
    CHECK(folded.vertices > 0, "foldable document renders");

    const int parity_vertices = frames[3].vertices;
    const uint32_t parity_hash = frames[3].hash;
    const int parity_folded_vertices = folded.vertices;
    RichMd::DestroyContext(context);
    CHECK(RichMd::GetHeadingCount(context) == 0, "destroyed context has no headings");

#if defined(RICHMD_TEST_DIRECT)
    RichMd::Shutdown();
#else
    distimgui_loader_plugin_shutdown(plugin);
    distimgui_loader_plugin_close(plugin);
#endif
    std::printf("PARITY_SIGNATURE hash=%08x vertices=%d textures=%d headings=%d folded=%d\n",
                parity_hash,
                parity_vertices,
                host_texture_count,
                heading_count,
                parity_folded_vertices);

    if (g_failures != 0)
    {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("richmd smoke: ok\n");
    return 0;
}
