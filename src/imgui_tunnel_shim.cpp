// Dear ImGui API adapter for the plugin side of the UI tunnel (imgui_rich_md).
//
// The unmodified upstream imgui_rich_md sources include imgui.h / imgui_internal.h and call
// ImGui::... functions, ImDrawList methods, ImFont/ImFontAtlas/ImFontBaked operations and read a
// few fields of ImGuiContext, ImGuiWindow, ImGuiIO and ImGuiStyle. This translation unit defines
// the symbols the linker asks for and forwards every call to the host through distimgui_ui_tunnel
// (host services version 5, UI tunnel version 4). No Dear ImGui source code is compiled into the
// plugin: the headers are used only for types and enums.

#ifndef IMGUI_DEFINE_MATH_OPERATORS
#define IMGUI_DEFINE_MATH_OPERATORS
#endif

#include "imgui_tunnel_shim.h"

#include "imgui.h"
#include "imgui_internal.h"

#include "host/distimgui_ui_tunnel.h"

#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace
{
const distimgui_host_services* g_host = nullptr;
const distimgui_ui_tunnel* g_ui = nullptr;

// Raw storage avoids running any Dear ImGui constructor (no Dear ImGui code is linked).
alignas(ImGuiContext) unsigned char g_context_storage[sizeof(ImGuiContext)];
alignas(ImGuiViewportP) unsigned char g_viewport_storage[sizeof(ImGuiViewportP)];
alignas(ImDrawList) unsigned char g_draw_list_storage[sizeof(ImDrawList)];
alignas(ImFontAtlas) unsigned char g_atlas_storage[sizeof(ImFontAtlas)];
alignas(ImFontBaked) unsigned char g_baked_storage[sizeof(ImFontBaked)];
alignas(ImGuiStorage) unsigned char g_storage_storage[sizeof(ImGuiStorage)];
ImGuiContext& g_context = *reinterpret_cast<ImGuiContext*>(g_context_storage);
ImGuiViewportP& g_viewport = *reinterpret_cast<ImGuiViewportP*>(g_viewport_storage);
ImDrawList& g_draw_list = *reinterpret_cast<ImDrawList*>(g_draw_list_storage);
ImFontAtlas& g_atlas = *reinterpret_cast<ImFontAtlas*>(g_atlas_storage);
ImFontBaked& g_baked = *reinterpret_cast<ImFontBaked*>(g_baked_storage);
ImGuiStorage& g_storage = *reinterpret_cast<ImGuiStorage*>(g_storage_storage);
std::string g_clipboard;

// Fake ImFont entries returned to the library; each maps to a font registered in the host atlas
// (host_font_id, 0 = the host's current font). Slot 0 is the placeholder for the host's font.
const int kMaxFakeFonts = 32;
alignas(ImFont) unsigned char g_fonts_storage[kMaxFakeFonts][sizeof(ImFont)];
alignas(ImFontConfig) unsigned char g_font_configs_storage[kMaxFakeFonts][sizeof(ImFontConfig)];
uint64_t g_font_host_ids[kMaxFakeFonts] = {};
int g_font_count = 0;

// Local font stack: keeps track of the fake font bound at each PushFont/PopFont so GetFont()
// returns the font the library pushed.
const int kMaxFontStack = 128;
struct FontStackEntry
{
    ImFont* font = nullptr;
    float size = 0.0f;
};
FontStackEntry g_font_stack[kMaxFontStack];
int g_font_stack_size = 0;
float g_base_font_size = 0.0f;

ImFont* FontAt(int slot)
{
    return reinterpret_cast<ImFont*>(g_fonts_storage[slot]);
}

ImFont* HostFont()
{
    return g_font_count > 0 ? FontAt(0) : nullptr;
}

ImFont* CurrentFont()
{
    if (g_font_stack_size > 0 && g_font_stack[g_font_stack_size - 1].font != nullptr)
    {
        return g_font_stack[g_font_stack_size - 1].font;
    }
    return HostFont();
}

float CurrentFontSize()
{
    if (g_font_stack_size > 0)
    {
        return g_font_stack[g_font_stack_size - 1].size;
    }
    return g_base_font_size;
}

void RefreshFontMetrics()
{
    g_context.Font = CurrentFont();
    g_context.FontBaked = &g_baked;
    g_context.FontSizeBase = CurrentFontSize();
    g_context.FontSize = g_ui != nullptr ? g_ui->get_font_size(g_host->user) : CurrentFontSize();
    g_context.FontBakedScale = 1.0f;
    g_baked.OwnerFont = g_context.Font;
    g_baked.Size = g_context.FontSize;
    g_baked.Ascent = g_ui != nullptr ? g_ui->get_font_baked_ascent(g_host->user) : g_context.FontSize * 0.8f;
    g_baked.Descent = 0.0f;
}

ImFont* CreateFakeFont(const char* name, uint64_t host_font_id, float legacy_size)
{
    if (g_font_count >= kMaxFakeFonts)
    {
        return nullptr;
    }
    const int slot = g_font_count++;
    std::memset(g_fonts_storage[slot], 0, sizeof(ImFont));
    std::memset(g_font_configs_storage[slot], 0, sizeof(ImFontConfig));
    ImFont* font = FontAt(slot);
    ImFontConfig* config = reinterpret_cast<ImFontConfig*>(g_font_configs_storage[slot]);
    std::snprintf(config->Name, sizeof(config->Name), "%s", name != nullptr ? name : "");
    config->FontDataOwnedByAtlas = false;
    config->SizePixels = legacy_size;
    font->OwnerAtlas = &g_atlas;
    font->LegacySize = legacy_size;
    font->LastBaked = &g_baked;
    font->FontId = static_cast<ImGuiID>(slot + 1);
    font->Sources.push_back(config);
    g_atlas.Fonts.push_back(font);
    g_font_host_ids[slot] = host_font_id;
    return font;
}

uint64_t HostFontId(ImFont* font)
{
    if (font == nullptr)
    {
        return 0u;
    }
    for (int i = 0; i < g_font_count; i++)
    {
        if (FontAt(i) == font)
        {
            return g_font_host_ids[i];
        }
    }
    return 0u;
}

// Each host ImGuiWindow (by ID) gets its own fake ImGuiWindow object.
const int kMaxFakeWindows = 16;
alignas(ImGuiWindow) unsigned char g_windows_storage[kMaxFakeWindows][sizeof(ImGuiWindow)];
ImGuiID g_window_ids[kMaxFakeWindows] = {};
int g_window_count = 0;

ImGuiWindow* FindWindow(ImGuiID id, bool create)
{
    if (id == 0u)
    {
        return nullptr;
    }
    for (int i = 0; i < g_window_count; i++)
    {
        if (g_window_ids[i] == id)
        {
            return reinterpret_cast<ImGuiWindow*>(g_windows_storage[i]);
        }
    }
    if (!create || g_window_count >= kMaxFakeWindows)
    {
        return nullptr;
    }
    const int slot = g_window_count++;
    g_window_ids[slot] = id;
    std::memset(g_windows_storage[slot], 0, sizeof(ImGuiWindow));
    ImGuiWindow* window = reinterpret_cast<ImGuiWindow*>(g_windows_storage[slot]);
    window->ID = id;
    window->ParentWindow = window;
    window->DrawList = &g_draw_list;
    window->Viewport = &g_viewport;
    window->DC.NavLayerCurrent = static_cast<ImGuiNavLayer>(0);
    return window;
}

uint32_t DecodeUtf8(const char*& text)
{
    const unsigned char* s = reinterpret_cast<const unsigned char*>(text);
    const unsigned char c = *s;
    if (c < 0x80u)
    {
        text += 1;
        return c;
    }
    if ((c & 0xE0u) == 0xC0u && (s[1] & 0xC0u) == 0x80u)
    {
        text += 2;
        return ((c & 0x1Fu) << 6) | (s[1] & 0x3Fu);
    }
    if ((c & 0xF0u) == 0xE0u && (s[1] & 0xC0u) == 0x80u && (s[2] & 0xC0u) == 0x80u)
    {
        text += 3;
        return ((c & 0x0Fu) << 12) | ((s[1] & 0x3Fu) << 6) | (s[2] & 0x3Fu);
    }
    if ((c & 0xF8u) == 0xF0u && (s[1] & 0xC0u) == 0x80u && (s[2] & 0xC0u) == 0x80u && (s[3] & 0xC0u) == 0x80u)
    {
        text += 4;
        return ((c & 0x07u) << 18) | ((s[1] & 0x3Fu) << 12) | ((s[2] & 0x3Fu) << 6) | (s[3] & 0x3Fu);
    }
    text += 1;
    return 0xFFFDu;
}

void ResetClipStack(const float clip[4])
{
    g_draw_list._ClipRectStack.resize(0);
    g_draw_list._ClipRectStack.push_back(ImVec4(clip[0], clip[1], clip[2], clip[3]));
}

void ApplyWindowState(const distimgui_ui_frame_state& state)
{
    ImGuiWindow* window = FindWindow(static_cast<ImGuiID>(state.window_id), true);
    if (window != nullptr)
    {
        window->ID = static_cast<ImGuiID>(state.window_id);
        window->Pos = ImVec2(state.window_pos[0], state.window_pos[1]);
        window->Size = ImVec2(state.window_size[0], state.window_size[1]);
        window->SizeFull = window->Size;
        window->Scroll = ImVec2(state.window_scroll[0], state.window_scroll[1]);
        window->ScrollMax = ImVec2(state.window_scroll_max[0], state.window_scroll_max[1]);
        window->WorkRect =
            ImRect(ImVec2(state.window_work_rect[0], state.window_work_rect[1]), ImVec2(state.window_work_rect[2], state.window_work_rect[3]));
        window->DecoInnerSizeY1 = state.window_deco_inner_y1;
        window->DecoOuterSizeY1 = state.window_deco_outer_y1;
        window->InnerRect =
            ImRect(ImVec2(state.window_inner_min[0], state.window_inner_min[1]), ImVec2(state.window_inner_max[0], state.window_inner_max[1]));
        window->ScrollbarX = state.window_scrollbar_x != 0;
        window->ScrollbarY = state.window_scrollbar_y != 0;
        window->ParentWindow = window;
        window->DrawList = &g_draw_list;
        window->Viewport = &g_viewport;
        g_context.CurrentWindow = window;
    }
    else
    {
        g_context.CurrentWindow = FindWindow(1u, true);
    }
    g_context.HoveredWindow = state.hovered_window_id != 0u ? FindWindow(static_cast<ImGuiID>(state.hovered_window_id), true) : nullptr;
    g_context.ActiveId = static_cast<ImGuiID>(state.active_id);
    g_viewport.ID = static_cast<ImGuiID>(state.viewport_id);
    g_context.NavCursorVisible = state.nav_cursor_visible != 0;
    ResetClipStack(state.clip_rect);
}

// Tracks the host's window->DC.IsSameLine for the fake current window. Upstream imgui_rich_md
// reads it (line_is_open()) to decide whether text ended with SameLine() and needs NewLine()
// before the next block; without this the list items and heading underlines merge into one line.
void SetSameLine(bool value)
{
    if (g_context.CurrentWindow != nullptr)
    {
        g_context.CurrentWindow->DC.IsSameLine = value;
    }
}

// Refreshes the fake current window, hovered window and clip stack from the host. Called after host
// operations that change the current window (child windows, popups, tooltips, combos).
void RefreshWindow()
{
    if (g_host == nullptr || g_ui == nullptr)
    {
        return;
    }
    distimgui_ui_frame_state state;
    std::memset(&state, 0, sizeof(state));
    state.struct_size = sizeof(state);
    g_ui->get_frame_state(g_host->user, &state);
    ApplyWindowState(state);
    SetSameLine(false);
}

void RefreshStyle()
{
    if (g_host == nullptr || g_ui == nullptr)
    {
        return;
    }
    g_ui->get_style(g_host->user, static_cast<void*>(&g_context.Style), static_cast<uint32_t>(sizeof(ImGuiStyle)));
}

std::vector<float> FlattenPoints(const ImVec2* points, int num_points)
{
    std::vector<float> xy;
    if (points != nullptr && num_points > 0)
    {
        xy.resize(static_cast<std::size_t>(num_points) * 2u);
        for (int i = 0; i < num_points; i++)
        {
            xy[static_cast<std::size_t>(i) * 2u] = points[i].x;
            xy[static_cast<std::size_t>(i) * 2u + 1u] = points[i].y;
        }
    }
    return xy;
}

void FormatV(const char* fmt, va_list args, char* buffer, std::size_t capacity)
{
    if (fmt == nullptr)
    {
        buffer[0] = '\0';
        return;
    }
    std::vsnprintf(buffer, capacity, fmt, args);
}

uint64_t TextureRefId(ImTextureRef ref)
{
    return static_cast<uint64_t>(ref._TexData != nullptr ? ref._TexData->TexID : ref._TexID);
}
}  // namespace

// Global context pointer declared in imgui_internal.h. The plugin's copy is hidden in the DLL.
ImGuiContext* GImGui = &g_context;

void ImGuiTunnel_SetHost(const distimgui_host_services* host)
{
    g_host = host;
    g_ui = host != nullptr && host->version >= 5u ? host->ui : nullptr;
    std::memset(g_context_storage, 0, sizeof(g_context_storage));
    std::memset(g_viewport_storage, 0, sizeof(g_viewport_storage));
    std::memset(g_draw_list_storage, 0, sizeof(g_draw_list_storage));
    std::memset(g_atlas_storage, 0, sizeof(g_atlas_storage));
    std::memset(g_baked_storage, 0, sizeof(g_baked_storage));
    std::memset(g_storage_storage, 0, sizeof(g_storage_storage));
    std::memset(g_fonts_storage, 0, sizeof(g_fonts_storage));
    std::memset(g_font_configs_storage, 0, sizeof(g_font_configs_storage));
    std::memset(g_font_host_ids, 0, sizeof(g_font_host_ids));
    g_font_count = 0;
    for (int i = 0; i < kMaxFontStack; i++)
    {
        g_font_stack[i].font = nullptr;
        g_font_stack[i].size = 0.0f;
    }
    g_font_stack_size = 0;
    g_base_font_size = 0.0f;
    std::memset(g_windows_storage, 0, sizeof(g_windows_storage));
    std::memset(g_window_ids, 0, sizeof(g_window_ids));
    g_window_count = 0;
    g_clipboard.clear();
    g_context.IO.Fonts = &g_atlas;
    g_viewport.ID = 0;
    g_context.CurrentWindow = FindWindow(1u, true);
    g_context.Font = CreateFakeFont("<host>", 0u, 0.0f);
    g_context.FontBaked = &g_baked;
    g_context.IO.BackendFlags = 0;
}

void ImGuiTunnel_BeginFrame()
{
    if (g_host == nullptr || g_ui == nullptr)
    {
        return;
    }
    distimgui_ui_frame_state state;
    std::memset(&state, 0, sizeof(state));
    state.struct_size = sizeof(state);
    g_ui->get_frame_state(g_host->user, &state);

    ImGuiIO& io = g_context.IO;
    io.Fonts = &g_atlas;
    io.ConfigInputTextCursorBlink = state.config_input_text_cursor_blink != 0;
    io.ConfigMacOSXBehaviors = state.config_macosx_behaviors != 0;
    io.ConfigFlags = static_cast<ImGuiConfigFlags>(state.config_flags);
    io.BackendFlags = static_cast<ImGuiBackendFlags>(state.backend_flags) & ~ImGuiBackendFlags_RendererHasTextures;
    io.DeltaTime = state.delta_time;
    io.MouseDoubleClickTime = state.mouse_double_click_time;
    io.WantCaptureMouse = state.want_capture_mouse != 0;
    io.WantTextInput = state.want_text_input != 0;
    io.KeyShift = state.key_shift != 0;
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    io.MousePos = ImVec2(state.mouse_pos[0], state.mouse_pos[1]);
    io.MouseDelta = ImVec2(state.mouse_delta[0], state.mouse_delta[1]);
    io.MouseWheel = state.mouse_wheel;
    for (int button = 0; button < 3; button++)
    {
        io.MouseClicked[button] = state.mouse_clicked[button] != 0;
        io.MouseReleased[button] = state.mouse_released[button] != 0;
        io.MouseClickedPos[button] = ImVec2(state.mouse_clicked_pos[button][0], state.mouse_clicked_pos[button][1]);
    }
    io.InputQueueCharacters.resize(0);
    if (state.text_length != 0u)
    {
        const char* text = state.text;
        const char* end = state.text + (state.text_length < sizeof(state.text) - 1u ? state.text_length : sizeof(state.text) - 1u);
        while (text < end && *text != '\0')
        {
            const uint32_t codepoint = DecodeUtf8(text);
            io.InputQueueCharacters.push_back(codepoint <= 0xFFFFu ? static_cast<ImWchar>(codepoint) : static_cast<ImWchar>(0xFFFDu));
        }
    }

    RefreshStyle();
    std::memset(static_cast<void*>(&g_context.PlatformImeData), 0, sizeof(g_context.PlatformImeData));
    ApplyWindowState(state);

    // The library follows a size pushed on the host before the plugin call through the ratio of
    // g.FontSizeBase to the first entry of the font stack.
    SetSameLine(false);
    g_base_font_size = state.font_size;
    g_font_stack_size = 1;
    g_font_stack[0].font = HostFont();
    g_font_stack[0].size = g_base_font_size;
    g_context.FontStack.resize(0);
    ImFontStackData base;
    base.Font = HostFont();
    base.FontSizeBeforeScaling = g_base_font_size;
    base.FontSizeAfterScaling = g_base_font_size;
    g_context.FontStack.push_back(base);

    g_atlas.TexRef._TexData = nullptr;
    g_atlas.TexRef._TexID = static_cast<ImTextureID>(g_ui->get_font_atlas_texture(g_host->user));
    RefreshFontMetrics();
}

void ImGuiTunnel_EndFrame()
{
    if (g_host == nullptr || g_ui == nullptr)
    {
        return;
    }
    g_ui->set_want_capture_mouse(g_host->user, g_context.IO.WantCaptureMouse ? 1 : 0);
}

/* ------------------------------------------------------------------ ImDrawList and splitter methods */

void ImDrawList::AddRectFilled(const ImVec2& p_min, const ImVec2& p_max, ImU32 col, float rounding, ImDrawFlags flags)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_rect_filled(g_host->user, p_min.x, p_min.y, p_max.x, p_max.y, col, rounding, static_cast<int32_t>(flags));
    }
}

void ImDrawList::AddRect(const ImVec2& p_min, const ImVec2& p_max, ImU32 col, float rounding, float thickness, ImDrawFlags flags)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_rect(g_host->user, p_min.x, p_min.y, p_max.x, p_max.y, col, rounding, thickness, static_cast<int32_t>(flags));
    }
}

void ImDrawList::AddLine(const ImVec2& p1, const ImVec2& p2, ImU32 col, float thickness, ImDrawFlags flags)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_line(g_host->user, p1.x, p1.y, p2.x, p2.y, col, thickness, static_cast<int32_t>(flags));
    }
}

void ImDrawList::AddCircle(const ImVec2& center, float radius, ImU32 col, int num_segments, float thickness, ImDrawFlags /*flags*/)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_circle(g_host->user, center.x, center.y, radius, col, num_segments, thickness);
    }
}

void ImDrawList::AddCircleFilled(const ImVec2& center, float radius, ImU32 col, int num_segments)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_circle_filled(g_host->user, center.x, center.y, radius, col, num_segments);
    }
}

void ImDrawList::AddTriangle(const ImVec2& p1, const ImVec2& p2, const ImVec2& p3, ImU32 col, float thickness, ImDrawFlags flags)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_triangle(g_host->user, p1.x, p1.y, p2.x, p2.y, p3.x, p3.y, col, thickness, static_cast<int32_t>(flags));
    }
}

void ImDrawList::AddTriangleFilled(const ImVec2& p1, const ImVec2& p2, const ImVec2& p3, ImU32 col)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_triangle_filled(g_host->user, p1.x, p1.y, p2.x, p2.y, p3.x, p3.y, col);
    }
}

void ImDrawList::AddEllipse(const ImVec2& center, const ImVec2& radius, ImU32 col, float rot, int num_segments, float thickness, ImDrawFlags flags)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_ellipse(g_host->user, center.x, center.y, radius.x, radius.y, col, rot, num_segments, thickness, static_cast<int32_t>(flags));
    }
}

void ImDrawList::AddEllipseFilled(const ImVec2& center, const ImVec2& radius, ImU32 col, float rot, int num_segments)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_ellipse_filled(g_host->user, center.x, center.y, radius.x, radius.y, col, rot, num_segments);
    }
}

void ImDrawList::AddConvexPolyFilled(const ImVec2* points, int num_points, ImU32 col, ImDrawFlags flags)
{
    if (g_ui == nullptr || points == nullptr || num_points <= 0)
    {
        return;
    }
    const std::vector<float> xy = FlattenPoints(points, num_points);
    g_ui->draw_convex_poly_filled(g_host->user, xy.data(), num_points, col, static_cast<int32_t>(flags));
}

void ImDrawList::AddConcavePolyFilled(const ImVec2* points, int num_points, ImU32 col)
{
    if (g_ui == nullptr || points == nullptr || num_points <= 0)
    {
        return;
    }
    const std::vector<float> xy = FlattenPoints(points, num_points);
    g_ui->draw_concave_poly_filled(g_host->user, xy.data(), num_points, col);
}

void ImDrawList::AddText(const ImVec2& pos, ImU32 col, const char* text_begin, const char* text_end)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_text(g_host->user, pos.x, pos.y, col, text_begin, text_end);
    }
}

void ImDrawList::AddText(ImFont* font,
                         float font_size,
                         const ImVec2& pos,
                         ImU32 col,
                         const char* text_begin,
                         const char* text_end,
                         float wrap_width,
                         const ImVec4* cpu_fine_clip_rect)
{
    if (g_ui == nullptr)
    {
        return;
    }
    float clip[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const float* clip_ptr = nullptr;
    if (cpu_fine_clip_rect != nullptr)
    {
        clip[0] = cpu_fine_clip_rect->x;
        clip[1] = cpu_fine_clip_rect->y;
        clip[2] = cpu_fine_clip_rect->z;
        clip[3] = cpu_fine_clip_rect->w;
        clip_ptr = clip;
    }
    const int32_t text_length = text_begin != nullptr && text_end != nullptr ? static_cast<int32_t>(text_end - text_begin) : -1;
    g_ui->draw_text_font(g_host->user, HostFontId(font), font_size, pos.x, pos.y, col, text_begin, text_length, wrap_width, clip_ptr);
}

void ImDrawList::_AddPolyline(const ImVec2* points, int num_points, ImU32 col, float thickness, ImDrawFlags flags, float /*max_inner_offset*/)
{
    if (g_ui == nullptr || points == nullptr || num_points <= 0)
    {
        return;
    }
    const std::vector<float> xy = FlattenPoints(points, num_points);
    g_ui->draw_polyline(g_host->user, xy.data(), num_points, col, thickness, static_cast<int32_t>(flags));
}

void ImDrawList::PushClipRect(const ImVec2& clip_rect_min, const ImVec2& clip_rect_max, bool intersect_with_current_clip_rect)
{
    ImVec4 clip(clip_rect_min.x, clip_rect_min.y, clip_rect_max.x, clip_rect_max.y);
    if (intersect_with_current_clip_rect && _ClipRectStack.Size > 0)
    {
        const ImVec4& prev = _ClipRectStack.back();
        clip.x = clip.x > prev.x ? clip.x : prev.x;
        clip.y = clip.y > prev.y ? clip.y : prev.y;
        clip.z = clip.z < prev.z ? clip.z : prev.z;
        clip.w = clip.w < prev.w ? clip.w : prev.w;
    }
    _ClipRectStack.push_back(clip);
    if (g_ui != nullptr)
    {
        g_ui->push_clip_rect(
            g_host->user, clip_rect_min.x, clip_rect_min.y, clip_rect_max.x, clip_rect_max.y, intersect_with_current_clip_rect ? 1 : 0);
    }
}

void ImDrawList::PopClipRect()
{
    if (_ClipRectStack.Size > 0)
    {
        _ClipRectStack.pop_back();
    }
    if (g_ui != nullptr)
    {
        g_ui->pop_clip_rect(g_host->user);
    }
}

void ImDrawListSplitter::ClearFreeMemory() {}

void ImDrawListSplitter::Split(ImDrawList* /*draw_list*/, int channels_count)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_channels_split(g_host->user, channels_count);
    }
}

void ImDrawListSplitter::Merge(ImDrawList* /*draw_list*/)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_channels_merge(g_host->user);
    }
}

void ImDrawListSplitter::SetCurrentChannel(ImDrawList* /*draw_list*/, int channel_idx)
{
    if (g_ui != nullptr)
    {
        g_ui->draw_channels_set_current(g_host->user, channel_idx);
    }
}

/* ------------------------------------------------------------------ fonts and texture data */

ImFontConfig::ImFontConfig()
{
    std::memset(static_cast<void*>(this), 0, sizeof(*this));
    FontDataOwnedByAtlas = true;
    OversampleH = 0;
    OversampleV = 0;
    GlyphMaxAdvanceX = FLT_MAX;
    RasterizerDensity = 1.0f;
}

ImFont* ImFontAtlas::AddFontDefault(const ImFontConfig* font_cfg)
{
    const char* name = font_cfg != nullptr && font_cfg->Name[0] != '\0' ? font_cfg->Name : "<default>";
    return CreateFakeFont(name, 0u, 13.0f);
}

ImFont* ImFontAtlas::AddFontFromMemoryTTF(
    void* font_data, int font_data_size, float size_pixels, const ImFontConfig* font_cfg, const ImWchar* /*glyph_ranges*/)
{
    const char* name = font_cfg != nullptr && font_cfg->Name[0] != '\0' ? font_cfg->Name : "font";
    const bool merge = font_cfg != nullptr && font_cfg->MergeMode && g_font_count > 1;
    if (merge)
    {
        // The host tunnel registers fonts one by one (no merge mode): keep the base font for a
        // merge source so the library's font family stays consistent.
        if (font_cfg->FontDataOwnedByAtlas)
        {
            IM_FREE(font_data);
        }
        return FontAt(g_font_count - 1);
    }
    uint64_t host_font_id = 0u;
    if (g_ui != nullptr && font_data != nullptr && font_data_size > 0)
    {
        host_font_id = g_ui->font_add_from_memory(g_host->user, font_data, static_cast<uint32_t>(font_data_size), size_pixels, name);
    }
    if (font_cfg != nullptr && font_cfg->FontDataOwnedByAtlas)
    {
        IM_FREE(font_data);
    }
    return CreateFakeFont(name, host_font_id, size_pixels);
}

ImVec2 ImFont::CalcTextSizeA(float size, float max_width, float wrap_width, const char* text_begin, const char* text_end, const char** out_remaining)
{
    if (g_ui == nullptr)
    {
        return ImVec2(0.0f, 0.0f);
    }
    const int32_t text_length = text_begin != nullptr && text_end != nullptr ? static_cast<int32_t>(text_end - text_begin) : -1;
    const distimgui_text_size result =
        g_ui->font_calc_text_size(g_host->user, HostFontId(this), size, max_width, wrap_width, text_begin, text_length);
    if (out_remaining != nullptr)
    {
        *out_remaining = result.remaining_offset >= 0 && text_begin != nullptr ? text_begin + result.remaining_offset : nullptr;
    }
    return ImVec2(result.width, result.height);
}

const char* ImFont::CalcWordWrapPosition(float size, const char* text, const char* text_end, float wrap_width)
{
    if (g_ui == nullptr || text == nullptr)
    {
        return text;
    }
    const int32_t text_length = text_end != nullptr ? static_cast<int32_t>(text_end - text) : -1;
    const int32_t offset = g_ui->font_calc_word_wrap_position(g_host->user, HostFontId(this), size, text, text_length, wrap_width);
    return text + (offset > 0 ? offset : 0);
}

void ImTextureData::Create(ImTextureFormat format, int w, int h)
{
    DestroyPixels();
    Format = format;
    Width = w;
    Height = h;
    BytesPerPixel = format == ImTextureFormat_RGBA32 ? 4 : 1;
    Pixels =
        static_cast<unsigned char*>(IM_ALLOC(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * static_cast<std::size_t>(BytesPerPixel)));
    UsedRect = ImTextureRect{0, 0, static_cast<unsigned short>(w), static_cast<unsigned short>(h)};
    UpdateRect = UsedRect;
}

void ImTextureData::DestroyPixels()
{
    if (Pixels != nullptr)
    {
        IM_FREE(Pixels);
        Pixels = nullptr;
    }
}

/* ------------------------------------------------------------------ context, IO, style, font */

namespace ImGui
{
ImGuiContext* GetCurrentContext()
{
    return &g_context;
}

ImGuiIO& GetIO()
{
    return g_context.IO;
}

ImGuiStyle& GetStyle()
{
    return g_context.Style;
}

ImFont* GetFont()
{
    return CurrentFont();
}

ImFontBaked* GetFontBaked()
{
    return &g_baked;
}

float GetFontSize()
{
    return g_ui != nullptr ? g_ui->get_font_size(g_host->user) : CurrentFontSize();
}

ImDrawList* GetWindowDrawList()
{
    return &g_draw_list;
}

ImGuiStorage* GetStateStorage()
{
    return &g_storage;
}

void* MemAlloc(size_t sz)
{
    return std::malloc(sz != 0 ? sz : 1);
}

void MemFree(void* ptr)
{
    std::free(ptr);
}

void PushFont(ImFont* font, float font_size_base_unscaled)
{
    if (g_ui == nullptr)
    {
        return;
    }
    if (font_size_base_unscaled <= 0.0f)
    {
        font_size_base_unscaled = CurrentFontSize();
    }
    g_ui->push_font_id(g_host->user, HostFontId(font), font_size_base_unscaled);
    if (g_font_stack_size < kMaxFontStack)
    {
        g_font_stack[g_font_stack_size].font = font != nullptr ? font : CurrentFont();
        g_font_stack[g_font_stack_size].size = font_size_base_unscaled;
        g_font_stack_size++;
    }
    RefreshFontMetrics();
    ImFontStackData entry;
    entry.Font = CurrentFont();
    entry.FontSizeBeforeScaling = font_size_base_unscaled;
    entry.FontSizeAfterScaling = g_context.FontSize;
    g_context.FontStack.push_back(entry);
}

void PopFont()
{
    if (g_ui == nullptr)
    {
        return;
    }
    g_ui->pop_font(g_host->user);
    if (g_font_stack_size > 1)
    {
        g_font_stack_size--;
    }
    if (g_context.FontStack.Size > 1)
    {
        g_context.FontStack.pop_back();
    }
    RefreshFontMetrics();
}

void SetClipboardText(const char* text)
{
    if (g_host != nullptr && g_host->io_set_clipboard != nullptr)
    {
        g_host->io_set_clipboard(g_host->user, text != nullptr ? text : "");
    }
}

const char* GetClipboardText()
{
    if (g_host == nullptr || g_host->io_get_clipboard == nullptr)
    {
        return "";
    }
    const uint32_t length = g_host->io_get_clipboard(g_host->user, nullptr, 0);
    g_clipboard.resize(static_cast<std::size_t>(length) + 1u);
    if (length != 0u)
    {
        g_host->io_get_clipboard(g_host->user, &g_clipboard[0], length + 1u);
    }
    g_clipboard.resize(static_cast<std::size_t>(length));
    return g_clipboard.c_str();
}

/* ------------------------------------------------------------------ windows, popups, tooltips, groups */

bool BeginChild(const char* str_id, const ImVec2& size, ImGuiChildFlags child_flags, ImGuiWindowFlags window_flags)
{
    const bool open =
        g_ui != nullptr &&
        g_ui->begin_child(g_host->user, str_id, size.x, size.y, static_cast<int32_t>(child_flags), static_cast<int32_t>(window_flags)) != 0;
    RefreshWindow();
    return open;
}

void EndChild()
{
    if (g_ui != nullptr)
    {
        g_ui->end_child(g_host->user);
    }
    RefreshWindow();
}

void BeginGroup()
{
    if (g_ui != nullptr)
    {
        g_ui->begin_group(g_host->user);
    }
}

void EndGroup()
{
    if (g_ui != nullptr)
    {
        g_ui->end_group(g_host->user);
        SetSameLine(false);
    }
}

bool BeginPopup(const char* str_id, ImGuiWindowFlags flags)
{
    const bool open = g_ui != nullptr && g_ui->begin_popup(g_host->user, str_id, static_cast<int32_t>(flags)) != 0;
    RefreshWindow();
    return open;
}

void EndPopup()
{
    if (g_ui != nullptr)
    {
        g_ui->end_popup(g_host->user);
    }
    RefreshWindow();
}

bool OpenPopup(const char* str_id, ImGuiPopupFlags popup_flags)
{
    if (g_ui != nullptr)
    {
        g_ui->open_popup(g_host->user, str_id, static_cast<int32_t>(popup_flags));
    }
    return true;
}

void CloseCurrentPopup()
{
    if (g_ui != nullptr)
    {
        g_ui->close_current_popup(g_host->user);
    }
}

bool BeginTooltip()
{
    const bool open = g_ui != nullptr && g_ui->begin_tooltip(g_host->user) != 0;
    RefreshWindow();
    return open;
}

void EndTooltip()
{
    if (g_ui != nullptr)
    {
        g_ui->end_tooltip(g_host->user);
    }
    RefreshWindow();
}

bool BeginCombo(const char* label, const char* preview_value, ImGuiComboFlags flags)
{
    const bool open = g_ui != nullptr && g_ui->begin_combo(g_host->user, label, preview_value, static_cast<int32_t>(flags)) != 0;
    if (open)
    {
        RefreshWindow();
    }
    return open;
}

void EndCombo()
{
    if (g_ui != nullptr)
    {
        g_ui->end_combo(g_host->user);
    }
    RefreshWindow();
}

bool BeginTabBar(const char* str_id, ImGuiTabBarFlags flags)
{
    return g_ui != nullptr && g_ui->begin_tab_bar(g_host->user, str_id, static_cast<int32_t>(flags)) != 0;
}

void EndTabBar()
{
    if (g_ui != nullptr)
    {
        g_ui->end_tab_bar(g_host->user);
    }
}

bool BeginTabItem(const char* label, bool* p_open, ImGuiTabItemFlags flags)
{
    if (g_ui == nullptr)
    {
        return false;
    }
    const int32_t result =
        g_ui->begin_tab_item(g_host->user, label, p_open != nullptr && *p_open ? 1 : 0, p_open != nullptr ? 1 : 0, static_cast<int32_t>(flags));
    if (p_open != nullptr)
    {
        *p_open = (result & 2) != 0;
    }
    return (result & 1) != 0;
}

void EndTabItem()
{
    if (g_ui != nullptr)
    {
        g_ui->end_tab_item(g_host->user);
    }
}

bool TabItemButton(const char* label, ImGuiTabItemFlags flags)
{
    const bool clicked = g_ui != nullptr && g_ui->tab_item_button(g_host->user, label, static_cast<int32_t>(flags)) != 0;
    SetSameLine(false);
    return clicked;
}

bool BeginTable(const char* str_id, int columns, ImGuiTableFlags flags, const ImVec2& outer_size, float inner_width)
{
    const bool open = g_ui != nullptr &&
                      g_ui->begin_table(g_host->user, str_id, columns, static_cast<int32_t>(flags), outer_size.x, outer_size.y, inner_width) != 0;
    SetSameLine(false);
    return open;
}

void EndTable()
{
    if (g_ui != nullptr)
    {
        g_ui->end_table(g_host->user);
        SetSameLine(false);
    }
}

void TableNextRow(ImGuiTableRowFlags row_flags, float min_row_height)
{
    if (g_ui != nullptr)
    {
        g_ui->table_next_row(g_host->user, static_cast<int32_t>(row_flags), min_row_height);
        SetSameLine(false);
    }
}

bool TableNextColumn()
{
    const bool open = g_ui != nullptr && g_ui->table_next_column(g_host->user) != 0;
    SetSameLine(false);
    return open;
}

bool CollapsingHeader(const char* label, ImGuiTreeNodeFlags flags)
{
    const bool open = g_ui != nullptr && g_ui->collapsing_header(g_host->user, label, static_cast<int32_t>(flags)) != 0;
    SetSameLine(false);
    return open;
}

void SetNextItemOpen(bool is_open, ImGuiCond cond)
{
    if (g_ui != nullptr)
    {
        g_ui->set_next_item_open(g_host->user, is_open ? 1 : 0, static_cast<int32_t>(cond));
    }
}

/* ------------------------------------------------------------------ widgets */

bool Button(const char* label, const ImVec2& size)
{
    const bool clicked = g_ui != nullptr && g_ui->button(g_host->user, label, size.x, size.y) != 0;
    SetSameLine(false);
    return clicked;
}

bool InvisibleButton(const char* str_id, const ImVec2& size, ImGuiButtonFlags flags)
{
    const bool clicked = g_ui != nullptr && g_ui->invisible_button(g_host->user, str_id, size.x, size.y, static_cast<int32_t>(flags)) != 0;
    SetSameLine(false);
    return clicked;
}

bool SmallButton(const char* label)
{
    const bool clicked = g_ui != nullptr && g_ui->small_button(g_host->user, label) != 0;
    SetSameLine(false);
    return clicked;
}

bool ArrowButton(const char* str_id, ImGuiDir dir)
{
    const bool clicked = g_ui != nullptr && g_ui->arrow_button(g_host->user, str_id, static_cast<int32_t>(dir)) != 0;
    SetSameLine(false);
    return clicked;
}

bool Selectable(const char* label, bool selected, ImGuiSelectableFlags flags, const ImVec2& size)
{
    const bool clicked = g_ui != nullptr && g_ui->selectable(g_host->user, label, selected ? 1 : 0, static_cast<int32_t>(flags), size.x, size.y) != 0;
    SetSameLine(false);
    return clicked;
}

bool Checkbox(const char* label, bool* v)
{
    if (g_ui == nullptr || v == nullptr)
    {
        return false;
    }
    const distimgui_int_result result = g_ui->checkbox(g_host->user, label, *v ? 1 : 0);
    *v = result.value != 0;
    SetSameLine(false);
    return result.changed != 0;
}

bool MenuItem(const char* label, const char* shortcut, bool selected, bool enabled)
{
    if (g_ui == nullptr)
    {
        return false;
    }
    const int32_t result = g_ui->menu_item(g_host->user, label, shortcut, selected ? 1 : 0, enabled ? 1 : 0);
    return (result & 1) != 0;
}

bool MenuItem(const char* label, const char* shortcut, bool* selected, bool enabled)
{
    if (g_ui == nullptr)
    {
        return false;
    }
    const int32_t result = g_ui->menu_item(g_host->user, label, shortcut, selected != nullptr && *selected ? 1 : 0, enabled ? 1 : 0);
    if (selected != nullptr)
    {
        *selected = (result & 2) != 0;
    }
    return (result & 1) != 0;
}

bool InputTextWithHint(const char* label,
                       const char* hint,
                       char* buf,
                       size_t buf_size,
                       ImGuiInputTextFlags flags,
                       ImGuiInputTextCallback /*callback*/,
                       void* /*user_data*/)
{
    if (g_ui == nullptr || buf == nullptr || buf_size == 0)
    {
        return false;
    }
    const bool changed = g_ui->input_text_with_hint(g_host->user, label, hint, buf, static_cast<int32_t>(flags)) != 0;
    uint32_t length = 0u;
    const char* result = g_ui->input_text_result(g_host->user, &length);
    if (result != nullptr)
    {
        const size_t copy = length < buf_size - 1u ? static_cast<size_t>(length) : buf_size - 1u;
        std::memcpy(buf, result, copy);
        buf[copy] = '\0';
    }
    return changed;
}

bool TextLink(const char* label)
{
    const bool clicked = g_ui != nullptr && g_ui->text_link(g_host->user, label) != 0;
    SetSameLine(false);
    return clicked;
}

void TextUnformatted(const char* text, const char* text_end)
{
    if (g_ui != nullptr)
    {
        g_ui->text_unformatted(g_host->user, text, text_end);
        SetSameLine(false);
    }
}

void Text(const char* fmt, ...)
{
    char buffer[4096];
    va_list args;
    va_start(args, fmt);
    FormatV(fmt, args, buffer, sizeof(buffer));
    va_end(args);
    if (g_ui != nullptr)
    {
        g_ui->text_unformatted(g_host->user, buffer, nullptr);
        SetSameLine(false);
    }
}

void TextColored(const ImVec4& col, const char* fmt, ...)
{
    char buffer[4096];
    va_list args;
    va_start(args, fmt);
    FormatV(fmt, args, buffer, sizeof(buffer));
    va_end(args);
    if (g_ui == nullptr)
    {
        return;
    }
    g_ui->push_style_color_vec4(g_host->user, static_cast<int32_t>(ImGuiCol_Text), col.x, col.y, col.z, col.w);
    g_ui->text_unformatted(g_host->user, buffer, nullptr);
    g_ui->pop_style_color(g_host->user, 1);
    SetSameLine(false);
}

void TextDisabled(const char* fmt, ...)
{
    char buffer[4096];
    va_list args;
    va_start(args, fmt);
    FormatV(fmt, args, buffer, sizeof(buffer));
    va_end(args);
    if (g_ui != nullptr)
    {
        g_ui->text_disabled(g_host->user, buffer);
        SetSameLine(false);
    }
}

void TextWrapped(const char* fmt, ...)
{
    char buffer[4096];
    va_list args;
    va_start(args, fmt);
    FormatV(fmt, args, buffer, sizeof(buffer));
    va_end(args);
    if (g_ui != nullptr)
    {
        g_ui->text_wrapped(g_host->user, buffer);
        SetSameLine(false);
    }
}

void SetTooltip(const char* fmt, ...)
{
    char buffer[4096];
    va_list args;
    va_start(args, fmt);
    FormatV(fmt, args, buffer, sizeof(buffer));
    va_end(args);
    if (g_ui != nullptr)
    {
        g_ui->set_tooltip(g_host->user, buffer);
    }
}

void Separator()
{
    if (g_ui != nullptr)
    {
        g_ui->separator(g_host->user);
        SetSameLine(false);
    }
}

void Spacing()
{
    if (g_ui != nullptr)
    {
        g_ui->spacing(g_host->user);
        SetSameLine(false);
    }
}

void Dummy(const ImVec2& size)
{
    if (g_ui != nullptr)
    {
        g_ui->dummy(g_host->user, size.x, size.y);
        SetSameLine(false);
    }
}

void Bullet()
{
    if (g_ui != nullptr)
    {
        g_ui->bullet(g_host->user);
        // Dear ImGui::Bullet() ends with SameLine(): the following text stays on the bullet line.
        SetSameLine(true);
    }
}

void NewLine()
{
    if (g_ui != nullptr)
    {
        g_ui->new_line(g_host->user);
        SetSameLine(false);
    }
}

void Image(ImTextureRef tex_ref, const ImVec2& image_size, const ImVec2& uv0, const ImVec2& uv1)
{
    if (g_ui == nullptr)
    {
        return;
    }
    g_ui->image(g_host->user, TextureRefId(tex_ref), image_size.x, image_size.y, uv0.x, uv0.y, uv1.x, uv1.y);
    SetSameLine(false);
}

/* ------------------------------------------------------------------ layout and window setup */

void SameLine(float offset_from_start_x, float spacing)
{
    if (g_ui != nullptr)
    {
        g_ui->same_line(g_host->user, offset_from_start_x, spacing);
        SetSameLine(true);
    }
}

void SetNextItemWidth(float item_width)
{
    if (g_ui != nullptr)
    {
        g_ui->set_next_item_width(g_host->user, item_width);
    }
}

void SetNextWindowPos(const ImVec2& pos, ImGuiCond cond, const ImVec2& pivot)
{
    if (g_ui != nullptr)
    {
        g_ui->set_next_window_pos(g_host->user, pos.x, pos.y, static_cast<int32_t>(cond), pivot.x, pivot.y);
    }
}

void SetNextWindowFocus()
{
    if (g_ui != nullptr)
    {
        g_ui->set_next_window_focus(g_host->user);
    }
}

void SetScrollHereY(float center_y_ratio)
{
    if (g_ui != nullptr)
    {
        g_ui->set_scroll_here_y(g_host->user, center_y_ratio);
    }
}

void SetScrollY(float scroll_y)
{
    if (g_ui != nullptr)
    {
        g_ui->set_scroll_y(g_host->user, scroll_y);
    }
}

void SetCursorScreenPos(const ImVec2& pos)
{
    if (g_ui != nullptr)
    {
        g_ui->set_cursor_screen_pos(g_host->user, pos.x, pos.y);
    }
}

void SetCursorPos(const ImVec2& local_pos)
{
    if (g_ui != nullptr)
    {
        g_ui->set_cursor_pos(g_host->user, local_pos.x, local_pos.y);
    }
}

void SetCursorPosX(float local_x)
{
    if (g_ui != nullptr)
    {
        g_ui->set_cursor_pos_x(g_host->user, local_x);
    }
}

void SetCursorPosY(float local_y)
{
    if (g_ui != nullptr)
    {
        g_ui->set_cursor_pos_y(g_host->user, local_y);
    }
}

void Indent(float indent_w)
{
    if (g_ui != nullptr)
    {
        g_ui->indent(g_host->user, indent_w);
    }
}

void Unindent(float indent_w)
{
    if (g_ui != nullptr)
    {
        g_ui->unindent(g_host->user, indent_w);
    }
}

void AlignTextToFramePadding()
{
    if (g_ui != nullptr)
    {
        g_ui->align_text_to_frame_padding(g_host->user);
    }
}

void SetKeyboardFocusHere(int offset)
{
    if (g_ui != nullptr)
    {
        g_ui->set_keyboard_focus_here(g_host->user, offset);
    }
}

void SetMouseCursor(ImGuiMouseCursor cursor_type)
{
    if (g_ui != nullptr)
    {
        g_ui->set_mouse_cursor(g_host->user, static_cast<int32_t>(cursor_type));
    }
}

/* ------------------------------------------------------------------ queries */

ImVec2 GetContentRegionAvail()
{
    float width = 0.0f;
    float height = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_content_region_avail(g_host->user, &width, &height);
    }
    return ImVec2(width, height);
}

ImVec2 GetCursorScreenPos()
{
    float x = 0.0f;
    float y = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_cursor_screen_pos(g_host->user, &x, &y);
    }
    return ImVec2(x, y);
}

ImVec2 GetCursorPos()
{
    float x = 0.0f;
    float y = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_cursor_pos(g_host->user, &x, &y);
    }
    return ImVec2(x, y);
}

float GetCursorPosX()
{
    return g_ui != nullptr ? g_ui->get_cursor_pos_x(g_host->user) : 0.0f;
}

float GetCursorPosY()
{
    return g_ui != nullptr ? g_ui->get_cursor_pos_y(g_host->user) : 0.0f;
}

ImVec2 GetItemRectMin()
{
    float x = 0.0f;
    float y = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_item_rect_min(g_host->user, &x, &y);
    }
    return ImVec2(x, y);
}

ImVec2 GetItemRectMax()
{
    float x = 0.0f;
    float y = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_item_rect_max(g_host->user, &x, &y);
    }
    return ImVec2(x, y);
}

ImVec2 GetItemRectSize()
{
    float width = 0.0f;
    float height = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_item_rect_size(g_host->user, &width, &height);
    }
    return ImVec2(width, height);
}

ImGuiID GetItemID()
{
    return g_ui != nullptr ? static_cast<ImGuiID>(g_ui->get_item_id(g_host->user)) : 0u;
}

float GetScrollY()
{
    return g_ui != nullptr ? g_ui->get_scroll_y(g_host->user) : 0.0f;
}

ImVec2 GetWindowPos()
{
    float x = 0.0f;
    float y = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_window_pos(g_host->user, &x, &y);
    }
    return ImVec2(x, y);
}

ImVec2 GetWindowSize()
{
    float width = 0.0f;
    float height = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_window_size(g_host->user, &width, &height);
    }
    return ImVec2(width, height);
}

float GetWindowWidth()
{
    return g_ui != nullptr ? g_ui->get_window_width(g_host->user) : 0.0f;
}

float GetWindowHeight()
{
    return g_ui != nullptr ? g_ui->get_window_height(g_host->user) : 0.0f;
}

float GetFrameHeight()
{
    return g_ui != nullptr ? g_ui->get_frame_height(g_host->user) : 0.0f;
}

float GetFrameHeightWithSpacing()
{
    return g_ui != nullptr ? g_ui->get_frame_height_with_spacing(g_host->user) : 0.0f;
}

float GetTextLineHeight()
{
    return g_ui != nullptr ? g_ui->get_text_line_height(g_host->user) : 0.0f;
}

double GetTime()
{
    return g_ui != nullptr ? g_ui->get_time(g_host->user) : 0.0;
}

int GetFrameCount()
{
    return g_ui != nullptr ? g_ui->get_frame_count(g_host->user) : 0;
}

ImGuiID GetID(const char* str_id)
{
    return g_ui != nullptr ? static_cast<ImGuiID>(g_ui->get_id(g_host->user, str_id)) : 0u;
}

ImVec2 CalcTextSize(const char* text, const char* text_end, bool hide_text_after_double_hash, float wrap_width)
{
    float width = 0.0f;
    float height = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->calc_text_size(g_host->user, text, text_end, hide_text_after_double_hash ? 1 : 0, wrap_width, &width, &height);
    }
    return ImVec2(width, height);
}

ImVec2 GetMousePos()
{
    return g_context.IO.MousePos;
}

int GetMouseClickedCount(ImGuiMouseButton button)
{
    return g_ui != nullptr ? g_ui->get_mouse_clicked_count(g_host->user, static_cast<int32_t>(button)) : 0;
}

ImRect GetWindowScrollbarRect(ImGuiWindow* /*window*/, ImGuiAxis axis)
{
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;
    if (g_ui != nullptr)
    {
        g_ui->get_window_scrollbar_rect(g_host->user, static_cast<int32_t>(axis), &x0, &y0, &x1, &y1);
    }
    return ImRect(ImVec2(x0, y0), ImVec2(x1, y1));
}

const ImVec4& GetStyleColorVec4(ImGuiCol idx)
{
    static ImVec4 result(0.0f, 0.0f, 0.0f, 1.0f);
    if (g_ui != nullptr)
    {
        const distimgui_color_rgba color = g_ui->get_style_color_vec4(g_host->user, static_cast<int32_t>(idx));
        result = ImVec4(color.r, color.g, color.b, color.a);
    }
    return result;
}

/* ------------------------------------------------------------------ input queries */

bool IsItemHovered(ImGuiHoveredFlags flags)
{
    return g_ui != nullptr && g_ui->is_item_hovered(g_host->user, static_cast<int32_t>(flags)) != 0;
}

bool IsItemActive()
{
    return g_ui != nullptr && g_ui->is_item_active(g_host->user) != 0;
}

bool IsItemDeactivated()
{
    return g_ui != nullptr && g_ui->is_item_deactivated(g_host->user) != 0;
}

bool IsItemVisible()
{
    return g_ui != nullptr && g_ui->is_item_visible(g_host->user) != 0;
}

bool IsAnyItemHovered()
{
    return g_ui != nullptr && g_ui->is_any_item_hovered(g_host->user) != 0;
}

bool IsWindowAppearing()
{
    return g_ui != nullptr && g_ui->is_window_appearing(g_host->user) != 0;
}

bool IsWindowFocused(ImGuiFocusedFlags flags)
{
    return g_ui != nullptr && g_ui->is_window_focused(g_host->user, static_cast<int32_t>(flags)) != 0;
}

bool IsWindowHovered(ImGuiHoveredFlags flags)
{
    return g_ui != nullptr && g_ui->is_window_hovered(g_host->user, static_cast<int32_t>(flags)) != 0;
}

bool IsMouseClicked(ImGuiMouseButton button, bool repeat)
{
    return g_ui != nullptr && g_ui->is_mouse_clicked(g_host->user, static_cast<int32_t>(button), repeat ? 1 : 0) != 0;
}

bool IsMouseDown(ImGuiMouseButton button)
{
    return g_ui != nullptr && g_ui->is_mouse_down(g_host->user, static_cast<int32_t>(button)) != 0;
}

bool IsMouseReleased(ImGuiMouseButton button)
{
    return g_ui != nullptr && g_ui->is_mouse_released(g_host->user, static_cast<int32_t>(button)) != 0;
}

bool IsMouseDragPastThreshold(ImGuiMouseButton button, float lock_threshold)
{
    return g_ui != nullptr && g_ui->is_mouse_drag_past_threshold(g_host->user, static_cast<int32_t>(button), lock_threshold) != 0;
}

bool IsMouseHoveringRect(const ImVec2& r_min, const ImVec2& r_max, bool clip)
{
    return g_ui != nullptr && g_ui->is_mouse_hovering_rect(g_host->user, r_min.x, r_min.y, r_max.x, r_max.y, clip ? 1 : 0) != 0;
}

bool IsMousePosValid(const ImVec2* mouse_pos)
{
    if (g_ui == nullptr)
    {
        return false;
    }
    const ImVec2 pos = mouse_pos != nullptr ? *mouse_pos : g_context.IO.MousePos;
    return g_ui->is_mouse_pos_valid(g_host->user, pos.x, pos.y) != 0;
}

bool IsRectVisible(const ImVec2& rect_min, const ImVec2& rect_max)
{
    return g_ui != nullptr && g_ui->is_rect_visible(g_host->user, rect_min.x, rect_min.y, rect_max.x, rect_max.y) != 0;
}

bool IsKeyPressed(ImGuiKey key, bool repeat)
{
    return g_ui != nullptr && g_ui->is_key_pressed(g_host->user, static_cast<int32_t>(key), repeat ? 1 : 0) != 0;
}

bool IsKeyChordPressed(ImGuiKeyChord key_chord, ImGuiInputFlags flags, ImGuiID owner_id)
{
    return g_ui != nullptr && g_ui->is_key_chord_pressed_ex(
                                  g_host->user, static_cast<int32_t>(key_chord), static_cast<int32_t>(flags), static_cast<uint32_t>(owner_id)) != 0;
}

bool Shortcut(ImGuiKeyChord key_chord, ImGuiInputFlags flags)
{
    return g_ui != nullptr && g_ui->shortcut(g_host->user, static_cast<int32_t>(key_chord), static_cast<int32_t>(flags)) != 0;
}

/* ------------------------------------------------------------------ item interaction and selection */

bool ButtonBehavior(const ImRect& bb, ImGuiID id, bool* out_hovered, bool* out_held, ImGuiButtonFlags flags)
{
    if (g_ui == nullptr)
    {
        return false;
    }
    const int32_t result =
        g_ui->button_behavior(g_host->user, bb.Min.x, bb.Min.y, bb.Max.x, bb.Max.y, static_cast<uint32_t>(id), static_cast<int32_t>(flags));
    if (out_hovered != nullptr)
    {
        *out_hovered = (result & 2) != 0;
    }
    if (out_held != nullptr)
    {
        *out_held = (result & 4) != 0;
    }
    return (result & 1) != 0;
}

bool ItemAdd(const ImRect& bb, ImGuiID id, const ImRect* /*nav_bb*/, ImGuiItemFlags extra_flags)
{
    return g_ui != nullptr &&
           g_ui->item_add(g_host->user, bb.Min.x, bb.Min.y, bb.Max.x, bb.Max.y, static_cast<uint32_t>(id), static_cast<int32_t>(extra_flags)) != 0;
}

void SetActiveID(ImGuiID id, ImGuiWindow* /*window*/)
{
    if (g_ui != nullptr)
    {
        g_ui->set_active_id(g_host->user, static_cast<uint32_t>(id));
    }
    g_context.ActiveId = id;
}

void ClearActiveID()
{
    if (g_ui != nullptr)
    {
        g_ui->clear_active_id(g_host->user);
    }
    g_context.ActiveId = 0u;
}

void KeepAliveID(ImGuiID id)
{
    if (g_ui != nullptr)
    {
        g_ui->keep_alive_id(g_host->user, static_cast<uint32_t>(id));
    }
}

void FocusWindow(ImGuiWindow* /*window*/, ImGuiFocusRequestFlags flags)
{
    if (g_ui != nullptr)
    {
        g_ui->focus_current_window(g_host->user, static_cast<int32_t>(flags));
    }
}

bool ErrorLog(const char* text)
{
    if (g_ui != nullptr)
    {
        g_ui->error_log(g_host->user, text != nullptr ? text : "");
    }
    return true;
}

void RenderArrow(ImDrawList* /*draw_list*/, ImVec2 pos, ImU32 col, ImGuiDir dir, float scale)
{
    if (g_ui != nullptr)
    {
        g_ui->render_arrow(g_host->user, pos.x, pos.y, col, static_cast<int32_t>(dir), scale);
    }
}

/* ------------------------------------------------------------------ colours, style, IDs */

ImU32 ColorConvertFloat4ToU32(const ImVec4& in)
{
    const float r = in.x < 0.0f ? 0.0f : (in.x > 1.0f ? 1.0f : in.x);
    const float g = in.y < 0.0f ? 0.0f : (in.y > 1.0f ? 1.0f : in.y);
    const float b = in.z < 0.0f ? 0.0f : (in.z > 1.0f ? 1.0f : in.z);
    const float a = in.w < 0.0f ? 0.0f : (in.w > 1.0f ? 1.0f : in.w);
    return static_cast<ImU32>(static_cast<int>(r * 255.0f + 0.5f)) | (static_cast<ImU32>(static_cast<int>(g * 255.0f + 0.5f)) << 8) |
           (static_cast<ImU32>(static_cast<int>(b * 255.0f + 0.5f)) << 16) | (static_cast<ImU32>(static_cast<int>(a * 255.0f + 0.5f)) << 24);
}

ImVec4 ColorConvertU32ToFloat4(ImU32 in)
{
    return ImVec4(static_cast<float>(in & 0xFFu) / 255.0f,
                  static_cast<float>((in >> 8) & 0xFFu) / 255.0f,
                  static_cast<float>((in >> 16) & 0xFFu) / 255.0f,
                  static_cast<float>((in >> 24) & 0xFFu) / 255.0f);
}

void ColorConvertHSVtoRGB(float h, float s, float v, float& out_r, float& out_g, float& out_b)
{
    if (s <= 0.0f)
    {
        out_r = out_g = out_b = v;
        return;
    }
    h = h - std::floor(h);
    const float h6 = h * 6.0f;
    const int sector = static_cast<int>(h6) % 6;
    const float f = h6 - std::floor(h6);
    const float p = v * (1.0f - s);
    const float q = v * (1.0f - s * f);
    const float t = v * (1.0f - s * (1.0f - f));
    switch (sector)
    {
        case 0:
            out_r = v;
            out_g = t;
            out_b = p;
            break;
        case 1:
            out_r = q;
            out_g = v;
            out_b = p;
            break;
        case 2:
            out_r = p;
            out_g = v;
            out_b = t;
            break;
        case 3:
            out_r = p;
            out_g = q;
            out_b = v;
            break;
        case 4:
            out_r = t;
            out_g = p;
            out_b = v;
            break;
        default:
            out_r = v;
            out_g = p;
            out_b = q;
            break;
    }
}

void ColorConvertRGBtoHSV(float r, float g, float b, float& out_h, float& out_s, float& out_v)
{
    const float k = r < g ? (r < b ? r : b) : (g < b ? g : b);
    const float v = r > g ? (r > b ? r : b) : (g > b ? g : b);
    const float delta = v - k;
    out_v = v;
    out_s = v <= 0.0f ? 0.0f : delta / v;
    if (delta <= 0.0f)
    {
        out_h = 0.0f;
        return;
    }
    float h;
    if (r == v)
    {
        h = (g - b) / delta;
    }
    else if (g == v)
    {
        h = 2.0f + (b - r) / delta;
    }
    else
    {
        h = 4.0f + (r - g) / delta;
    }
    h /= 6.0f;
    if (h < 0.0f)
    {
        h += 1.0f;
    }
    out_h = h;
}

ImU32 GetColorU32(ImGuiCol idx, float alpha_mul)
{
    return g_ui != nullptr ? g_ui->get_color_u32_idx(g_host->user, static_cast<int32_t>(idx), alpha_mul) : 0u;
}

ImU32 GetColorU32(const ImVec4& col)
{
    return ColorConvertFloat4ToU32(ImVec4(col.x, col.y, col.z, col.w * g_context.Style.Alpha));
}

ImU32 GetColorU32(ImU32 col, float alpha_mul)
{
    return g_ui != nullptr ? g_ui->get_color_u32_col(g_host->user, col, alpha_mul) : col;
}

void PushStyleColor(ImGuiCol idx, ImU32 col)
{
    if (g_ui != nullptr)
    {
        g_ui->push_style_color_u32(g_host->user, static_cast<int32_t>(idx), col);
    }
}

void PushStyleColor(ImGuiCol idx, const ImVec4& col)
{
    if (g_ui != nullptr)
    {
        g_ui->push_style_color_vec4(g_host->user, static_cast<int32_t>(idx), col.x, col.y, col.z, col.w);
    }
}

void PopStyleColor(int count)
{
    if (g_ui != nullptr)
    {
        g_ui->pop_style_color(g_host->user, count);
    }
}

void PushID(const char* str_id)
{
    if (g_ui != nullptr && str_id != nullptr)
    {
        g_ui->push_id(g_host->user, static_cast<int32_t>(static_cast<uint32_t>(GetID(str_id))));
    }
}

void PushID(int int_id)
{
    if (g_ui != nullptr)
    {
        g_ui->push_id(g_host->user, int_id);
    }
}

void PopID()
{
    if (g_ui != nullptr)
    {
        g_ui->pop_id(g_host->user);
    }
}
}  // namespace ImGui

/* ------------------------------------------------------------------ ImGuiStorage (host window state storage) */

int ImGuiStorage::GetInt(ImGuiID key, int default_value) const
{
    return g_ui != nullptr ? g_ui->state_get_int(g_host->user, static_cast<uint32_t>(key), default_value) : default_value;
}

void ImGuiStorage::SetInt(ImGuiID key, int value)
{
    if (g_ui != nullptr)
    {
        g_ui->state_set_int(g_host->user, static_cast<uint32_t>(key), value);
    }
}

bool ImGuiStorage::GetBool(ImGuiID key, bool default_value) const
{
    return g_ui != nullptr ? g_ui->state_get_bool(g_host->user, static_cast<uint32_t>(key), default_value ? 1 : 0) != 0 : default_value;
}

void ImGuiStorage::SetBool(ImGuiID key, bool value)
{
    if (g_ui != nullptr)
    {
        g_ui->state_set_bool(g_host->user, static_cast<uint32_t>(key), value ? 1 : 0);
    }
}

float ImGuiStorage::GetFloat(ImGuiID key, float default_value) const
{
    return g_ui != nullptr ? g_ui->state_get_float(g_host->user, static_cast<uint32_t>(key), default_value) : default_value;
}

void ImGuiStorage::SetFloat(ImGuiID key, float value)
{
    if (g_ui != nullptr)
    {
        g_ui->state_set_float(g_host->user, static_cast<uint32_t>(key), value);
    }
}

/* ------------------------------------------------------------------ internal helpers used by imgui_internal.h */

ImGuiID ImHashStr(const char* data_p, size_t data_size, ImGuiID seed)
{
    ImGuiID hash = seed != 0u ? seed : 2166136261u;
    if (data_p == nullptr)
    {
        return hash;
    }
    if (data_size == 0u)
    {
        data_size = std::strlen(data_p);
    }
    for (size_t i = 0; i < data_size; i++)
    {
        hash ^= static_cast<unsigned char>(data_p[i]);
        hash *= 16777619u;
    }
    return hash;
}

void ImStrncpy(char* dst, const char* src, size_t count)
{
    if (count < 1 || dst == nullptr)
    {
        return;
    }
    if (src == nullptr)
    {
        dst[0] = '\0';
        return;
    }
    const size_t copy = std::strlen(src) < count - 1 ? std::strlen(src) : count - 1;
    if (copy > 0)
    {
        std::memcpy(dst, src, copy);
    }
    dst[copy] = '\0';
}

int ImTextCharFromUtf8(unsigned int* out_char, const char* in_text, const char* in_text_end)
{
    if (in_text == nullptr || in_text_end == nullptr || in_text >= in_text_end)
    {
        if (out_char != nullptr)
        {
            *out_char = 0;
        }
        return 0;
    }
    const unsigned char* s = reinterpret_cast<const unsigned char*>(in_text);
    const unsigned char c = s[0];
    unsigned int result = 0xFFFDu;
    int length = 1;
    if (c < 0x80u)
    {
        result = c;
        length = 1;
    }
    else if ((c & 0xE0u) == 0xC0u)
    {
        result = c & 0x1Fu;
        length = 2;
    }
    else if ((c & 0xF0u) == 0xE0u)
    {
        result = c & 0x0Fu;
        length = 3;
    }
    else if ((c & 0xF8u) == 0xF0u)
    {
        result = c & 0x07u;
        length = 4;
    }
    else
    {
        result = 0xFFFDu;
        length = 1;
    }
    if (length > 1)
    {
        for (int i = 1; i < length; i++)
        {
            if (in_text + i >= in_text_end)
            {
                if (out_char != nullptr)
                {
                    *out_char = 0xFFFDu;
                }
                return i;
            }
            const unsigned char cc = s[i];
            if ((cc & 0xC0u) != 0x80u)
            {
                if (out_char != nullptr)
                {
                    *out_char = 0xFFFDu;
                }
                return i;
            }
            result = (result << 6) | (cc & 0x3Fu);
        }
    }
    if (out_char != nullptr)
    {
        *out_char = result;
    }
    return length;
}

int ImTextCharToUtf8(char out_buf[5], unsigned int c)
{
    if (out_buf == nullptr)
    {
        return 0;
    }
    if (c < 0x80u)
    {
        out_buf[0] = static_cast<char>(c);
        out_buf[1] = '\0';
        return 1;
    }
    if (c < 0x800u)
    {
        out_buf[0] = static_cast<char>(0xC0u | (c >> 6));
        out_buf[1] = static_cast<char>(0x80u | (c & 0x3Fu));
        out_buf[2] = '\0';
        return 2;
    }
    if (c < 0x10000u)
    {
        out_buf[0] = static_cast<char>(0xE0u | (c >> 12));
        out_buf[1] = static_cast<char>(0x80u | ((c >> 6) & 0x3Fu));
        out_buf[2] = static_cast<char>(0x80u | (c & 0x3Fu));
        out_buf[3] = '\0';
        return 3;
    }
    if (c <= 0x10FFFFu)
    {
        out_buf[0] = static_cast<char>(0xF0u | (c >> 18));
        out_buf[1] = static_cast<char>(0x80u | ((c >> 12) & 0x3Fu));
        out_buf[2] = static_cast<char>(0x80u | ((c >> 6) & 0x3Fu));
        out_buf[3] = static_cast<char>(0x80u | (c & 0x3Fu));
        out_buf[4] = '\0';
        return 4;
    }
    out_buf[0] = '\0';
    return 0;
}

namespace ImGui
{
void RegisterUserTexture(ImTextureData* /*tex*/) {}

void UnregisterUserTexture(ImTextureData* /*tex*/) {}
}  // namespace ImGui
