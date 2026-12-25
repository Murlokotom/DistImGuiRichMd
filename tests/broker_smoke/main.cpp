// Broker test for the imgui_rich_md plugin: the plugin runs in a separate broker process, its
// markdown calls go through the broker CALL channel and its Dear ImGui calls travel back to the
// host through the UI tunnel over shared memory (UI_CALL / UI_REPLY).

#include "imgui.h"

#include "dist/distimgui_renderer_null.h"
#include "host/distimgui_broker.h"
#include "host/distimgui_host.h"
#include "host/distimgui_host_services.h"
#include "host/distimgui_ui_tunnel.h"
#include "renderer/distimgui_renderer_caps.h"

#include <windows.h>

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

int32_t Call(distimgui_broker* broker, const char* function, distimgui_arg* args, uint32_t count, int32_t* result = nullptr)
{
    return distimgui_broker_call(broker, "richmd", function, args, count, result);
}

const char* kMarkdown = "# Broker\n"
                        "\n"
                        "$E = mc^2$ and $\\frac{1}{2}$\n"
                        "\n"
                        "## Math\n"
                        "\n"
                        "| A | B |\n"
                        "|---|---|\n"
                        "| 1 | 2 |\n";

struct FrameResult
{
    uint32_t hash = 0;
    bool shown = false;
    int vertices = 0;
};

FrameResult RunFrame(distimgui_broker* broker, int32_t context)
{
    distimgui_null_new_frame();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(720.0f, 520.0f), ImGuiCond_Always);
    ImGui::Begin("richmd host");
    const char* id = "##readme";
    distimgui_arg args[3] = {};
    args[0].kind = DISTIMGUI_ARG_INT;
    args[0].value = &context;
    args[1].kind = DISTIMGUI_ARG_STR;
    args[1].value = const_cast<char*>(id);
    args[2].kind = DISTIMGUI_ARG_STR;
    args[2].value = const_cast<char*>(kMarkdown);
    int32_t shown = 0;
    const int32_t status = Call(broker, "RenderDocument", args, 3, &shown);
    ImGui::End();
    ImGui::Render();
    ImDrawData* draw_data = ImGui::GetDrawData();
    distimgui_null_render_draw_data(draw_data);
    distimgui_host_services_poll();
    FrameResult result;
    result.hash = HashGeometry(draw_data);
    result.shown = status == 0 && shown != 0;
    result.vertices = draw_data->TotalVtxCount;
    return result;
}
}  // namespace

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: richmd_broker_test <broker-exe> <plugin>\n");
        return 2;
    }

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800.0f, 600.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.Fonts->AddFontDefault();
    io.AddMousePosEvent(-3.402823466e+38F, -3.402823466e+38F);
    distimgui_null_init();

    distimgui_render_caps caps = {};
    CHECK(distimgui_renderer_caps(&caps) == 0, "null renderer caps");
    distimgui_host_services_set_render_caps(&caps);
    const distimgui_host_services* services = distimgui_host_services_instance();
    CHECK(services->ui != nullptr && services->ui->version == DISTIMGUI_UI_TUNNEL_VERSION, "host UI tunnel");

    const char* reason = nullptr;
    distimgui_broker* broker = distimgui_broker_start(argv[1], argv[2], &caps, &reason);
    CHECK(broker != nullptr, reason != nullptr && reason[0] != '\0' ? reason : "broker start");
    if (broker == nullptr)
    {
        std::fprintf(stderr, "broker start failed: %s\n", reason != nullptr ? reason : "(no reason)");
        return 1;
    }
    std::printf(
        "broker: process %u (host %u)\n", static_cast<unsigned>(distimgui_broker_process_id(broker)), static_cast<unsigned>(GetCurrentProcessId()));
    CHECK(distimgui_broker_process_id(broker) != GetCurrentProcessId(), "the plugin runs in another process");

    int32_t flags = 128;  // ContextFlag_WithLatex
    distimgui_arg context_args[1] = {};
    context_args[0].kind = DISTIMGUI_ARG_INT;
    context_args[0].value = &flags;
    int32_t context = 0;
    CHECK(Call(broker, "CreateContextEx", context_args, 1, &context) == 0 && context >= 1, "CreateContextEx over the broker");

    FrameResult frame;
    const ULONGLONG start = GetTickCount64();
    for (int i = 0; i < 3; i++)
    {
        frame = RunFrame(broker, context);
    }
    const ULONGLONG elapsed = GetTickCount64() - start;
    std::printf("broker richmd: hash %08x, vertices %d, 3 frames in %llu ms\n", frame.hash, frame.vertices, static_cast<unsigned long long>(elapsed));
    CHECK(frame.shown, "RenderDocument over the broker");
    CHECK(frame.vertices > 100, "the document drawn in the broker has geometry");
    CHECK(frame.hash != 0u, "geometry hash from the broker");

    distimgui_arg context_arg[1] = {};
    context_arg[0].kind = DISTIMGUI_ARG_INT;
    context_arg[0].value = &context;
    int32_t has_latex = 0;
    CHECK(Call(broker, "HasLatex", context_arg, 1, &has_latex) == 0 && has_latex == 1, "HasLatex over the broker");

    int32_t heading_count = 0;
    CHECK(Call(broker, "GetHeadingCount", context_arg, 1, &heading_count) == 0 && heading_count == 2, "GetHeadingCount over the broker");
    const int host_texture_count = ImGui::GetPlatformIO().Textures.Size;
    std::printf("broker host textures: %d\n", host_texture_count);
    CHECK(host_texture_count >= 3, "the LaTeX formulas were uploaded as host textures over the broker");

    int32_t index = 0;
    distimgui_arg level_args[2] = {};
    level_args[0] = context_arg[0];
    level_args[1].kind = DISTIMGUI_ARG_INT;
    level_args[1].value = &index;
    int32_t level = 0;
    CHECK(Call(broker, "GetHeadingLevel", level_args, 2, &level) == 0 && level == 1, "GetHeadingLevel over the broker");
    index = 1;
    level = 0;
    CHECK(Call(broker, "GetHeadingLevel", level_args, 2, &level) == 0 && level == 2, "second heading level over the broker");

    CHECK(Call(broker, "DestroyContext", context_arg, 1) == 0, "DestroyContext over the broker");
    distimgui_broker_stop(broker);
    distimgui_host_services_reset();
    distimgui_null_shutdown();
    ImGui::DestroyContext();

    if (g_failures != 0)
    {
        std::fprintf(stderr, "richmd broker: %d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("richmd broker: ok\n");
    return 0;
}
