// Interactive imgui_rich_md demo: distimgui::Runner owns the window, context, platform/renderer
// and plugin loading; the Markdown plugin renders inside the Runner frame.

#include "distimgui_richmd/richmd.hpp"

#include "imgui.h"

#include "sdk/distimgui_runner.hpp"

#include <cstdio>
#include <filesystem>
#include <string>

#if !defined(DISTIMGUIRICHMD_STATIC) && !defined(DISTIMGUIRICHMD_SHARED)
#define RICHMD_DEMO_IPLUGIN 1
#endif

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace
{
int g_context = 0;
bool g_foldable = false;
bool g_show_toc = false;

const char* const kPluginFileName =
#if defined(_WIN32)
    "libdistimgui_richmd_iplugin.dll";
#else
    "libdistimgui_richmd_iplugin.so";
#endif

const char* kDocument = "# imgui_rich_md\n"
                        "\n"
                        "Rich Markdown for **Dear ImGui**, rendered by a distimgui plugin: *selectable text*,\n"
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

std::string ExecutableDir(const char* argv0)
{
#if defined(_WIN32)
    char buffer[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameA(nullptr, buffer, static_cast<DWORD>(sizeof(buffer)));
    if (length > 0 && length < sizeof(buffer))
    {
        return std::filesystem::path(std::string(buffer, length)).parent_path().string();
    }
#elif defined(__linux__)
    char buffer[4096] = {};
    const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (length > 0)
    {
        buffer[length] = '\0';
        return std::filesystem::path(std::string(buffer, static_cast<std::size_t>(length))).parent_path().string();
    }
#endif
    std::error_code ec;
    const std::filesystem::path path = std::filesystem::weakly_canonical(std::filesystem::absolute(argv0), ec);
    return ec ? std::filesystem::current_path().string() : path.parent_path().string();
}

std::string PluginPath(const char* argv0)
{
    const std::filesystem::path beside_exe = std::filesystem::path(ExecutableDir(argv0)) / kPluginFileName;
    std::error_code ec;
    if (std::filesystem::exists(beside_exe, ec))
    {
        return beside_exe.string();
    }
    return kPluginFileName;
}

void DrawUi()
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
#if defined(RICHMD_DEMO_IPLUGIN)
    const std::string plugin_path = argc > 1 ? argv[1] : PluginPath(argc > 0 ? argv[0] : nullptr);
#else
    (void)argc;
    (void)argv;
#endif

    distimgui::RunnerParams params;
    params.window.title = "imgui_rich_md - distimgui";
    params.window.width = 1100;
    params.window.height = 760;
    params.window.visible = true;
    params.show_gui = []()
    {
        DrawUi();
    };

    distimgui::Runner runner(params);
    if (!runner.Initialize())
    {
        std::fprintf(stderr, "demo: %s\n", runner.Error().c_str());
        return 1;
    }

#if defined(RICHMD_DEMO_IPLUGIN)
    std::string error;
    if (!runner.LoadPlugin(plugin_path, &error))
    {
        std::fprintf(stderr, "demo: cannot load %s: %s\n", plugin_path.c_str(), error.c_str());
        runner.Shutdown();
        return 2;
    }
#endif

    if (!RichMd::Available() || !RichMd::Initialize())
    {
        std::fprintf(stderr, "demo: richmd plugin is not available\n");
        runner.Shutdown();
        return 2;
    }

    g_context = RichMd::CreateContextEx(RichMd::ContextFlag_WithLatex);
    if (g_context < 1)
    {
        std::fprintf(stderr, "demo: CreateContext failed\n");
        runner.Shutdown();
        return 4;
    }

    while (runner.BeginFrame())
    {
        runner.Params().show_gui();
        runner.EndFrame();
    }

    RichMd::DestroyContext(g_context);
    g_context = 0;
    RichMd::Shutdown();
    runner.Shutdown();
    return 0;
}
