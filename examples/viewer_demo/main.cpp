// Interactive imgui_rich_md demo: a display module draws the window, the isolated plugin renders
// the markdown. The app includes no Dear ImGui backend header and no RichMd class: only the free
// functions from distimgui_richmd/richmd.hpp.

#include "distimgui_richmd/richmd.hpp"

#include "imgui.h"

#include "dist/distimgui_backend.h"
#include "dist/distimgui_display.h"
#include "dist/distimgui_fonts.h"

#if defined(DISTIMGUIRICHMD_STATIC) || defined(DISTIMGUIRICHMD_SHARED)
#define RICHMD_DEMO_DIRECT 1
#else
#include "host/distimgui_host_services.h"
#include "host/distimgui_plugin.h"
#include "loader/distimgui_loader.h"
#include "renderer/distimgui_renderer_caps.h"
#endif

#include <cstdio>
#include <string>

namespace
{
int g_context = 0;
#if !defined(RICHMD_DEMO_DIRECT)
distimgui_plugin_handle* g_plugin = nullptr;
const char* kPluginPath = "libdistimgui_richmd_iplugin.dll";
#endif
bool g_foldable = false;
bool g_show_toc = false;

const char* kDocument = "# imgui_rich_md\n"
                        "\n"
                        "Rich Markdown for **Dear ImGui**, rendered by an isolated distimgui plugin: *selectable text*,\n"
                        "tables, code, images, admonitions and Mermaid diagrams.\n"
                        "\n"
                        "> Note: the unmodified upstream sources run against the host's Dear ImGui through the UI tunnel.\n"
                        "\n"
                        "## Features\n"
                        "\n"
                        "- Headings, lists, quotes and links\n"
                        "- Tables and fenced code blocks\n"
                        "- Mermaid flowcharts\n"
                        "\n"
                        "## Math\n"
                        "\n"
                        "Inline math $E = mc^2$ and a display formula:\n"
                        "\n"
                        "$$\\int_0^1 x^2\\,dx = \\frac{1}{3}, \\qquad \\sum_{n=1}^{\\infty} \\frac{1}{n^2} = \\frac{\\pi^2}{6}$$\n"
                        "\n"
                        "| Feature | Status |\n"
                        "|---------|--------|\n"
                        "| Fonts   | host atlas |\n"
                        "| Icons   | host textures |\n"
                        "| Mermaid | yes |\n"
                        "\n"
                        "## Code\n"
                        "\n"
                        "```cpp\n"
                        "int md = RichMd::CreateContext();\n"
                        "RichMd::RenderDocument(md, \"##doc\", markdown);\n"
                        "```\n"
                        "\n"
                        "## Diagram\n"
                        "\n"
                        "```mermaid\n"
                        "flowchart LR\n"
                        "  A[Markdown] --> B[RichMd] --> C[Host draw list]\n"
                        "```\n"
                        "\n"
                        "## Links\n"
                        "\n"
                        "Visit [Dear ImGui](https://github.com/ocornut/imgui) or [imgui_rich_md](https://github.com/pthom/imgui_rich_md).\n";

void Ui(void* /*user*/)
{
    ImGui::SetNextWindowPos(ImVec2(8.0f, 8.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetIO().DisplaySize.x - 16.0f, ImGui::GetIO().DisplaySize.y - 16.0f), ImGuiCond_Always);
    ImGui::Begin("imgui_rich_md", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoTitleBar);

    if (ImGui::Button(g_foldable ? "Foldable headings: on" : "Foldable headings: off"))
    {
        g_foldable = !g_foldable;
        RichMd::SetFoldableHeadings(g_context, g_foldable);
    }
    ImGui::SameLine();
    if (ImGui::Button(g_show_toc ? "Hide headings" : "Show headings"))
    {
        g_show_toc = !g_show_toc;
    }
    ImGui::SameLine();
    ImGui::Text("headings: %d", RichMd::GetHeadingCount(g_context));

    if (g_show_toc)
    {
        const int count = RichMd::GetHeadingCount(g_context);
        for (int i = 0; i < count; i++)
        {
            const std::string text = RichMd::GetHeadingText(g_context, i);
            const int level = RichMd::GetHeadingLevel(g_context, i);
            ImGui::Indent(static_cast<float>(level - 1) * 12.0f);
            if (ImGui::SmallButton(text.c_str()))
            {
                RichMd::ScrollToHeading(g_context, text.c_str());
            }
            ImGui::Unindent(static_cast<float>(level - 1) * 12.0f);
        }
        ImGui::Separator();
    }

    RichMd::RenderDocument(g_context, "##demo_doc", kDocument);

    const std::string link = RichMd::TakeLinkClick(g_context);
    if (!link.empty())
    {
        std::printf("link clicked: %s\n", link.c_str());
    }
    const std::string log = RichMd::TakeLog(g_context);
    if (!log.empty())
    {
        std::printf("richmd log: %s\n", log.c_str());
    }

    ImGui::End();
}
}  // namespace

int main(int argc, char** argv)
{
#if defined(RICHMD_DEMO_DIRECT)
    (void)argc;
    (void)argv;
#else
    if (argc > 1)
    {
        kPluginPath = argv[1];
    }
#endif

    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    if (distimgui_fonts_apply() != 0)
    {
        std::fprintf(stderr, "font module failed\n");
        return 1;
    }
    ImGui::GetIO().Fonts->AddFontDefault();

#if defined(RICHMD_DEMO_DIRECT)
    if (!RichMd::Available() || !RichMd::Initialize())
    {
        std::fprintf(stderr, "richmd plugin is not available\n");
        return 2;
    }
#else
    distimgui_render_caps caps = {};
    caps.struct_size = sizeof(caps);
    std::snprintf(caps.backend, sizeof(caps.backend), "%s", "opengl3");
    caps.pixel_formats = DISTIMGUI_TEXTURE_RGBA32 | DISTIMGUI_TEXTURE_ALPHA8;
    caps.max_texture_size = 16384u;
    caps.flags = DISTIMGUI_RENDER_FLAG_TEXTURE_UPDATES;
    distimgui_host_services_set_render_caps(&caps);

    g_plugin = distimgui_loader_plugin_open(kPluginPath);
    if (g_plugin == nullptr)
    {
        std::fprintf(stderr, "cannot open %s: %s\n", kPluginPath, distimgui_loader_error());
        return 2;
    }
    const char* reason = nullptr;
    if (distimgui_loader_plugin_init(g_plugin, distimgui_host_services_instance(), &reason) != DISTIMGUI_PLUGIN_OK)
    {
        std::fprintf(stderr, "plugin init failed: %s\n", reason != nullptr ? reason : "(no reason)");
        return 3;
    }
#endif

    g_context = RichMd::CreateContextEx(RichMd::ContextFlag_WithLatex);
    if (g_context < 1)
    {
        std::fprintf(stderr, "CreateContext failed\n");
        return 4;
    }

    distimgui_display_desc description = {};
    description.width = 1100;
    description.height = 760;
    description.title = "imgui_rich_md - distimgui";
    description.visible = 1;
    distimgui_display* display = nullptr;
    if (distimgui_display_create(&description, &display) != 0)
    {
        std::fprintf(stderr, "display failed (backend '%s')\n", distimgui_backend_current());
        return 5;
    }
    const int status = distimgui_display_run(display, Ui, nullptr);
    distimgui_display_destroy(display);

    RichMd::DestroyContext(g_context);
#if defined(RICHMD_DEMO_DIRECT)
    RichMd::Shutdown();
#else
    distimgui_loader_plugin_shutdown(g_plugin);
    distimgui_loader_plugin_close(g_plugin);
#endif
    ImGui::DestroyContext();
    return status == 0 ? 0 : 6;
}
