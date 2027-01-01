// imgui_rich_md as an isolated distimgui widget plugin (host services range 5..5, UI tunnel v6).
//
// The unmodified upstream sources (downloaded at configure time from the pinned repository commit)
// and md4c are compiled against the host's Dear ImGui headers for types and enums only; every
// ImGui call they make is implemented by imgui_tunnel_shim.cpp and forwarded to the host through
// distimgui_ui_tunnel. No Dear ImGui source is compiled into the plugin.
//
// The tunnel module "richmd" exposes free functions: contexts are integer handles, all objects and
// memory stay inside the plugin. Images loaded by the library are uploaded as host textures.

#include "imgui.h"
#if defined(DISTIMGUIRICHMD_DIRECT)
#include "imgui_internal.h"
#endif
#include "imgui_rich_md/rich_md.h"
#include "imgui_rich_md/rich_md_host.h"

#include "tunnel/distimgui_tunnel.h"

#if defined(DISTIMGUIRICHMD_DIRECT)
#define DISTRICHMD_DIRECT 1
#define ImGuiTunnel_BeginFrame() ((void)0)
#define ImGuiTunnel_EndFrame() ((void)0)
#include "host/distimgui_host_services.h"
#else
#include "imgui_tunnel_shim.h"

#include "host/distimgui_host.h"
#include "host/distimgui_plugin.h"
#include "host/distimgui_ui_tunnel.h"
#include "sdk/distimgui_sdk.hpp"
#endif

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace
{
struct RichSlot
{
    RichMd::Context* context = nullptr;
    bool foldable_headings = false;
    std::string last_link;
    int32_t link_clicks = 0;
};

struct PluginState
{
#if !defined(DISTRICHMD_DIRECT)
    const distimgui_host_services* host = nullptr;
#endif
    std::vector<RichSlot*> slots;  // context handle = index + 1
    std::string last_log;
};

PluginState* g_state = nullptr;

RichSlot* SlotFromHandle(int32_t handle)
{
    if (g_state == nullptr || handle < 1 || static_cast<std::size_t>(handle) > g_state->slots.size())
    {
        return nullptr;
    }
    return g_state->slots[static_cast<std::size_t>(handle - 1)];
}

RichMd::MarkdownTexture UploadRgba(const unsigned char* rgba, int width, int height)
{
    RichMd::MarkdownTexture texture;
    if (g_state == nullptr || rgba == nullptr || width <= 0 || height <= 0)
    {
        return texture;
    }
#if defined(DISTRICHMD_DIRECT)
    if (ImGui::GetCurrentContext() == nullptr)
    {
        return texture;
    }
    ImTextureData* tex = IM_NEW(ImTextureData)();
    tex->Create(ImTextureFormat_RGBA32, width, height);
    std::memcpy(tex->GetPixels(), rgba, static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);
    tex->SetStatus(ImTextureStatus_WantCreate);
    ImGui::RegisterUserTexture(tex);
    texture.ref = tex->GetTexRef();
    texture.size = ImVec2(static_cast<float>(width), static_cast<float>(height));
    // The texture stays registered with Dear ImGui for the lifetime of the process; the renderer
    // owns its GPU resource and releasing it safely would need renderer-side destruction tracking.
    texture.keepAlive = std::shared_ptr<void>(tex, [](void*) {});
    return texture;
#else
    if (g_state->host == nullptr || g_state->host->texture_create == nullptr)
    {
        return texture;
    }
    distimgui_texture_desc desc = {};
    desc.struct_size = sizeof(desc);
    desc.width = static_cast<uint32_t>(width);
    desc.height = static_cast<uint32_t>(height);
    desc.format = DISTIMGUI_TEXTURE_RGBA32;
    desc.pixels = rgba;
    desc.pixels_size = static_cast<uint32_t>(width) * static_cast<uint32_t>(height) * 4u;
    distimgui_texture_id id = 0;
    const distimgui_host_services* host = g_state->host;
    if (host->texture_create(host->user, &desc, &id) != 0 || id == 0)
    {
        return texture;
    }
    texture.ref._TexData = nullptr;
    texture.ref._TexID = static_cast<ImTextureID>(id);
    texture.size = ImVec2(static_cast<float>(width), static_cast<float>(height));
    const distimgui_texture_id owned = id;
    texture.keepAlive = std::shared_ptr<void>(reinterpret_cast<void*>(static_cast<uintptr_t>(id)),
                                              [host, owned](void*)
                                              {
                                                  if (host->texture_destroy != nullptr)
                                                  {
                                                      host->texture_destroy(host->user, owned);
                                                  }
                                              });
    return texture;
#endif
}

void PluginLog(const std::string& message)
{
    if (g_state != nullptr)
    {
        g_state->last_log = message;
    }
}

PluginState* EnsureState()
{
    if (g_state == nullptr)
    {
        PluginState* state = new PluginState();
        g_state = state;
        RichMd::HostServices services;
        services.UploadRgba = &UploadRgba;
        services.Log = &PluginLog;
        RichMd::SetHostServices(services);
    }
    return g_state;
}

/* ------------------------------------------------------------------ tunnel argument helpers */

int32_t Arity(uint32_t count, uint32_t expected)
{
    return count < expected ? DISTIMGUI_CALL_TOO_FEW_ARGS : DISTIMGUI_CALL_TOO_MANY_ARGS;
}

bool IntArg(const distimgui_arg& arg, int32_t** out)
{
    if (arg.kind != DISTIMGUI_ARG_INT || arg.value == nullptr)
    {
        return false;
    }
    *out = static_cast<int32_t*>(arg.value);
    return true;
}

bool FloatArg(const distimgui_arg& arg, float** out)
{
    if (arg.kind != DISTIMGUI_ARG_FLOAT || arg.value == nullptr)
    {
        return false;
    }
    *out = static_cast<float*>(arg.value);
    return true;
}

bool StrArg(const distimgui_arg& arg, const char** out)
{
    if (arg.kind != DISTIMGUI_ARG_STR)
    {
        return false;
    }
    *out = arg.value != nullptr ? static_cast<const char*>(arg.value) : "";
    return true;
}

bool BufArg(const distimgui_arg& arg, char** out)
{
    if (arg.kind != DISTIMGUI_ARG_BUF || arg.value == nullptr)
    {
        return false;
    }
    *out = static_cast<char*>(arg.value);
    return true;
}

void WriteString(const std::string& text, distimgui_arg* arg, int32_t* result)
{
    char* buffer = static_cast<char*>(arg->value);
    const uint32_t capacity = arg->capacity;
    if (buffer != nullptr && capacity > 0u)
    {
        const std::size_t copy = text.size() < capacity - 1u ? text.size() : capacity - 1u;
        if (copy != 0u)
        {
            std::memcpy(buffer, text.data(), copy);
        }
        buffer[copy] = '\0';
    }
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(text.size());
    }
}

/* ------------------------------------------------------------------ context adapters */

int32_t AdaptCreateContext(distimgui_arg* /*args*/, uint32_t count, int32_t* result)
{
    if (count != 0u)
    {
        return DISTIMGUI_CALL_TOO_MANY_ARGS;
    }
    if (g_state == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    RichSlot* slot = new RichSlot();
    slot->context = RichMd::CreateContext();
    if (slot->context == nullptr)
    {
        delete slot;
        if (result != nullptr)
        {
            *result = 0;
        }
        return DISTIMGUI_CALL_OK;
    }
    g_state->slots.push_back(slot);
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(g_state->slots.size());
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptCreateContextEx(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    int32_t* flags = nullptr;
    if (!IntArg(args[0], &flags))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    if (g_state == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    RichMd::MarkdownOptions options;
    options.foldableHeadings = (*flags & 1) != 0;
    options.selectableText = (*flags & 2) == 0;
    options.autolinks = (*flags & 4) == 0;
    options.hardSoftBreaks = (*flags & 8) != 0;
    options.highlight = (*flags & 16) == 0;
    options.subscripts = (*flags & 32) != 0;
    options.superscripts = (*flags & 64) != 0;
    options.withLatex = (*flags & 128) != 0;

    RichSlot* slot = new RichSlot();
    slot->foldable_headings = options.foldableHeadings;
    slot->context = RichMd::CreateContext(options);
    if (slot->context == nullptr)
    {
        delete slot;
        if (result != nullptr)
        {
            *result = 0;
        }
        return DISTIMGUI_CALL_OK;
    }
    g_state->slots.push_back(slot);
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(g_state->slots.size());
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptDestroyContext(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    int32_t* handle = nullptr;
    if (!IntArg(args[0], &handle))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    RichMd::SetCurrentContext(slot->context);
    RichMd::DestroyContext(slot->context);
    slot->context = nullptr;
    g_state->slots[static_cast<std::size_t>(*handle - 1)] = nullptr;
    delete slot;
    RichMd::SetCurrentContext(nullptr);
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ rendering adapters */

int32_t AdaptRender(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    const char* markdown = nullptr;
    if (!IntArg(args[0], &handle) || !StrArg(args[1], &markdown))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    ImGuiTunnel_BeginFrame();
    RichMd::SetCurrentContext(slot->context);
    RichMd::Render(markdown != nullptr ? markdown : "");
    ImGuiTunnel_EndFrame();
    if (result != nullptr)
    {
        *result = 1;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptRenderRaw(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    const char* markdown = nullptr;
    if (!IntArg(args[0], &handle) || !StrArg(args[1], &markdown))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    ImGuiTunnel_BeginFrame();
    RichMd::SetCurrentContext(slot->context);
    RichMd::RenderRaw(markdown != nullptr ? markdown : "");
    ImGuiTunnel_EndFrame();
    if (result != nullptr)
    {
        *result = 1;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptRenderDocument(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 3u)
    {
        return Arity(count, 3u);
    }
    int32_t* handle = nullptr;
    const char* id = nullptr;
    const char* markdown = nullptr;
    if (!IntArg(args[0], &handle) || !StrArg(args[1], &id) || !StrArg(args[2], &markdown))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    RichMd::DocumentOptions options;
    options.foldableHeadings = slot->foldable_headings;
    ImGuiTunnel_BeginFrame();
    RichMd::SetCurrentContext(slot->context);
    RichMd::RenderDocument(id != nullptr && id[0] != '\0' ? id : "##richmd", markdown != nullptr ? markdown : "", ImVec2(0.0f, 0.0f), options);
    ImGuiTunnel_EndFrame();
    if (result != nullptr)
    {
        *result = 1;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptBeginDocument(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    const char* id = nullptr;
    if (!IntArg(args[0], &handle) || !StrArg(args[1], &id))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    RichMd::DocumentOptions options;
    options.foldableHeadings = slot->foldable_headings;
    ImGuiTunnel_BeginFrame();
    RichMd::SetCurrentContext(slot->context);
    RichMd::BeginDocument(id != nullptr && id[0] != '\0' ? id : "##richmd", ImVec2(0.0f, 0.0f), options);
    ImGuiTunnel_EndFrame();
    if (result != nullptr)
    {
        *result = 1;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptEndDocument(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    int32_t* handle = nullptr;
    if (!IntArg(args[0], &handle))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    ImGuiTunnel_BeginFrame();
    RichMd::SetCurrentContext(slot->context);
    RichMd::EndDocument();
    ImGuiTunnel_EndFrame();
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptRenderFolding(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 4u)
    {
        return Arity(count, 4u);
    }
    int32_t* handle = nullptr;
    const char* id = nullptr;
    const char* markdown = nullptr;
    int32_t* start_folded = nullptr;
    if (!IntArg(args[0], &handle) || !StrArg(args[1], &id) || !StrArg(args[2], &markdown) || !IntArg(args[3], &start_folded))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    RichMd::FoldingTextOptions options;
    options.startFolded = start_folded != nullptr && *start_folded != 0;
    ImGuiTunnel_BeginFrame();
    RichMd::SetCurrentContext(slot->context);
    const bool open = RichMd::RenderFolding(id != nullptr && id[0] != '\0' ? id : "##richmd_fold", markdown != nullptr ? markdown : "", options);
    ImGuiTunnel_EndFrame();
    if (result != nullptr)
    {
        *result = open ? 1 : 0;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptScrollToHeading(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    const char* title = nullptr;
    if (!IntArg(args[0], &handle) || !StrArg(args[1], &title))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    ImGuiTunnel_BeginFrame();
    RichMd::SetCurrentContext(slot->context);
    RichMd::ScrollToHeading(title != nullptr ? title : "");
    ImGuiTunnel_EndFrame();
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ headings and options */

int32_t AdaptGetHeadingCount(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    int32_t* handle = nullptr;
    if (!IntArg(args[0], &handle))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    RichMd::SetCurrentContext(slot->context);
    if (result != nullptr)
    {
        *result = static_cast<int32_t>(RichMd::LastRenderHeadings().size());
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetHeadingLevel(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    int32_t* index = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &index))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    RichMd::SetCurrentContext(slot->context);
    const std::vector<RichMd::Heading>& headings = RichMd::LastRenderHeadings();
    const bool valid = index != nullptr && *index >= 0 && static_cast<std::size_t>(*index) < headings.size();
    if (result != nullptr)
    {
        *result = valid ? headings[static_cast<std::size_t>(*index)].level : 0;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetHeadingY(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 3u)
    {
        return Arity(count, 3u);
    }
    int32_t* handle = nullptr;
    int32_t* index = nullptr;
    float* value = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &index) || !FloatArg(args[2], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    RichMd::SetCurrentContext(slot->context);
    const std::vector<RichMd::Heading>& headings = RichMd::LastRenderHeadings();
    const bool valid = index != nullptr && *index >= 0 && static_cast<std::size_t>(*index) < headings.size();
    if (value != nullptr)
    {
        *value = valid ? headings[static_cast<std::size_t>(*index)].y : 0.0f;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetHeadingHidden(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    int32_t* index = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &index))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    RichMd::SetCurrentContext(slot->context);
    const std::vector<RichMd::Heading>& headings = RichMd::LastRenderHeadings();
    const bool valid = index != nullptr && *index >= 0 && static_cast<std::size_t>(*index) < headings.size();
    if (result != nullptr)
    {
        *result = valid && headings[static_cast<std::size_t>(*index)].hidden ? 1 : 0;
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetHeadingText(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 3u)
    {
        return Arity(count, 3u);
    }
    int32_t* handle = nullptr;
    int32_t* index = nullptr;
    char* buffer = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &index) || !BufArg(args[2], &buffer))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    (void)buffer;
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    RichMd::SetCurrentContext(slot->context);
    const std::vector<RichMd::Heading>& headings = RichMd::LastRenderHeadings();
    if (index == nullptr || *index < 0 || static_cast<std::size_t>(*index) >= headings.size())
    {
        WriteString("", &args[2], result);
        return DISTIMGUI_CALL_OK;
    }
    WriteString(headings[static_cast<std::size_t>(*index)].text, &args[2], result);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetHeadingSlug(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 3u)
    {
        return Arity(count, 3u);
    }
    int32_t* handle = nullptr;
    int32_t* index = nullptr;
    char* buffer = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &index) || !BufArg(args[2], &buffer))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    (void)buffer;
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    RichMd::SetCurrentContext(slot->context);
    const std::vector<RichMd::Heading>& headings = RichMd::LastRenderHeadings();
    if (index == nullptr || *index < 0 || static_cast<std::size_t>(*index) >= headings.size())
    {
        WriteString("", &args[2], result);
        return DISTIMGUI_CALL_OK;
    }
    WriteString(headings[static_cast<std::size_t>(*index)].slug, &args[2], result);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetSelectableTextDefault(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    int32_t* enabled = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &enabled))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    RichMd::SetCurrentContext(slot->context);
    RichMd::SetSelectableTextDefault(enabled != nullptr && *enabled != 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetFoldableHeadings(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    int32_t* enabled = nullptr;
    if (!IntArg(args[0], &handle) || !IntArg(args[1], &enabled))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    slot->foldable_headings = enabled != nullptr && *enabled != 0;
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptHasLatex(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    int32_t* handle = nullptr;
    if (!IntArg(args[0], &handle))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    RichMd::SetCurrentContext(slot->context);
    if (result != nullptr)
    {
        *result = RichMd::HasLatex() ? 1 : 0;
    }
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ links, log, version, assets */

int32_t AdaptTakeLinkClick(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    char* buffer = nullptr;
    if (!IntArg(args[0], &handle) || !BufArg(args[1], &buffer))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    (void)buffer;
    RichSlot* slot = SlotFromHandle(*handle);
    if (slot == nullptr || slot->context == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    if (slot->link_clicks > 0)
    {
        slot->link_clicks--;
        const std::string link = slot->last_link;
        if (slot->link_clicks == 0)
        {
            slot->last_link.clear();
        }
        WriteString(link, &args[1], result);
    }
    else
    {
        WriteString("", &args[1], result);
    }
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptTakeLog(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count != 2u)
    {
        return Arity(count, 2u);
    }
    int32_t* handle = nullptr;
    char* buffer = nullptr;
    if (!IntArg(args[0], &handle) || !BufArg(args[1], &buffer))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    (void)buffer;
    if (SlotFromHandle(*handle) == nullptr || g_state == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    WriteString(g_state->last_log, &args[1], result);
    g_state->last_log.clear();
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetAssetsFolder(distimgui_arg* args, uint32_t count, int32_t* /*result*/)
{
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    const char* folder = nullptr;
    if (!StrArg(args[0], &folder))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    RichMd::SetAssetsFolder(folder != nullptr ? folder : "");
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptGetVersion(distimgui_arg* args, uint32_t count, int32_t* result)
{
    char* buffer = nullptr;
    if (count != 1u)
    {
        return Arity(count, 1u);
    }
    if (!BufArg(args[0], &buffer))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    (void)buffer;
    WriteString(IMGUI_RICHMD_VERSION, &args[0], result);
    return DISTIMGUI_CALL_OK;
}

/* ------------------------------------------------------------------ tunnel table */

const uint32_t kInt[] = {DISTIMGUI_ARG_INT};
const uint32_t kIntInt[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT};
const uint32_t kIntIntFloat[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_FLOAT};
const uint32_t kIntIntBuf[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_BUF};
const uint32_t kIntStr[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_STR};
const uint32_t kIntBuf[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_BUF};
const uint32_t kIntStrStr[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_STR, DISTIMGUI_ARG_STR};
const uint32_t kIntStrStrInt[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_STR, DISTIMGUI_ARG_STR, DISTIMGUI_ARG_INT};
const uint32_t kStr[] = {DISTIMGUI_ARG_STR};
const uint32_t kBuf[] = {DISTIMGUI_ARG_BUF};

const distimgui_tunnel_entry kEntries[] = {
    {"CreateContext", 0u, 0u, 1u, nullptr, &AdaptCreateContext},
    {"CreateContextEx", 1u, 1u, 1u, kInt, &AdaptCreateContextEx},
    {"DestroyContext", 1u, 1u, 0u, kInt, &AdaptDestroyContext},
    {"Render", 2u, 2u, 1u, kIntStr, &AdaptRender},
    {"RenderRaw", 2u, 2u, 1u, kIntStr, &AdaptRenderRaw},
    {"RenderDocument", 3u, 3u, 1u, kIntStrStr, &AdaptRenderDocument},
    {"BeginDocument", 2u, 2u, 1u, kIntStr, &AdaptBeginDocument},
    {"EndDocument", 1u, 1u, 0u, kInt, &AdaptEndDocument},
    {"RenderFolding", 4u, 4u, 1u, kIntStrStrInt, &AdaptRenderFolding},
    {"ScrollToHeading", 2u, 2u, 0u, kIntStr, &AdaptScrollToHeading},
    {"GetHeadingCount", 1u, 1u, 1u, kInt, &AdaptGetHeadingCount},
    {"GetHeadingLevel", 2u, 2u, 1u, kIntInt, &AdaptGetHeadingLevel},
    {"GetHeadingY", 3u, 3u, 0u, kIntIntFloat, &AdaptGetHeadingY},
    {"GetHeadingHidden", 2u, 2u, 1u, kIntInt, &AdaptGetHeadingHidden},
    {"GetHeadingText", 3u, 3u, 1u, kIntIntBuf, &AdaptGetHeadingText},
    {"GetHeadingSlug", 3u, 3u, 1u, kIntIntBuf, &AdaptGetHeadingSlug},
    {"SetSelectableTextDefault", 2u, 2u, 0u, kIntInt, &AdaptSetSelectableTextDefault},
    {"SetFoldableHeadings", 2u, 2u, 0u, kIntInt, &AdaptSetFoldableHeadings},
    {"HasLatex", 1u, 1u, 1u, kInt, &AdaptHasLatex},
    {"TakeLinkClick", 2u, 2u, 1u, kIntBuf, &AdaptTakeLinkClick},
    {"TakeLog", 2u, 2u, 1u, kIntBuf, &AdaptTakeLog},
    {"SetAssetsFolder", 1u, 1u, 0u, kStr, &AdaptSetAssetsFolder},
    {"GetVersion", 1u, 1u, 1u, kBuf, &AdaptGetVersion},
};

#if defined(DISTRICHMD_DIRECT)
#if defined(DISTIMGUIRICHMD_SHARED) && defined(_WIN32)
#define DISTIMGUI_PLUGIN_EXPORT __declspec(dllexport)
#elif !defined(_WIN32)
#define DISTIMGUI_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define DISTIMGUI_PLUGIN_EXPORT
#endif

extern "C" DISTIMGUI_PLUGIN_EXPORT int distimgui_richmd_invoke(const char* function, distimgui_arg* args, std::uint32_t count, std::int32_t* result)
{
    if (function == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    EnsureState();
    for (const distimgui_tunnel_entry& entry : kEntries)
    {
        if (entry.name != nullptr && std::strcmp(entry.name, function) == 0)
        {
            return entry.adapter(args, count, result);
        }
    }
    return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
}
}  // namespace
#else
/* ------------------------------------------------------------------ plugin lifecycle */

const char* CompilerName()
{
#if defined(__clang__)
    return "clang " __clang_version__;
#elif defined(__GNUC__)
    return "gcc " __VERSION__;
#else
    return "unknown";
#endif
}

int32_t PluginInit(const distimgui_host_services* host, void** out_state, const char** out_reason)
{
    if (out_state != nullptr)
    {
        *out_state = nullptr;
    }
    if (host == nullptr || out_state == nullptr)
    {
        if (out_reason != nullptr)
        {
            *out_reason = "host services are missing";
        }
        return DISTIMGUI_PLUGIN_ERROR;
    }
    const distimgui_ui_tunnel* ui = host->ui;
    if (host->version < 5u || host->struct_size < sizeof(distimgui_host_services) || ui == nullptr || ui->struct_size < sizeof(distimgui_ui_tunnel) ||
        ui->version < DISTIMGUI_UI_TUNNEL_VERSION || ui->get_frame_state == nullptr || ui->set_want_capture_mouse == nullptr ||
        ui->begin_child == nullptr || ui->end_child == nullptr || ui->calc_text_size == nullptr || ui->get_style == nullptr ||
        ui->get_font_size == nullptr || ui->get_font_baked_ascent == nullptr || ui->get_font_atlas_texture == nullptr ||
        ui->font_add_from_memory == nullptr || ui->push_font_id == nullptr || ui->pop_font == nullptr || ui->font_calc_text_size == nullptr ||
        ui->font_calc_word_wrap_position == nullptr || ui->state_get_int == nullptr || ui->state_set_int == nullptr ||
        ui->get_cursor_pos == nullptr || ui->get_cursor_pos_x == nullptr || ui->get_cursor_pos_y == nullptr || ui->get_item_rect_min == nullptr ||
        ui->get_item_rect_max == nullptr || ui->get_item_rect_size == nullptr || ui->get_item_id == nullptr || ui->get_frame_count == nullptr ||
        ui->draw_text_font == nullptr || ui->draw_convex_poly_filled == nullptr || ui->draw_concave_poly_filled == nullptr ||
        ui->draw_ellipse == nullptr || ui->draw_ellipse_filled == nullptr || ui->draw_triangle_filled == nullptr || ui->begin_table == nullptr ||
        ui->end_table == nullptr || ui->table_next_row == nullptr || ui->table_next_column == nullptr || ui->begin_tab_bar == nullptr ||
        ui->end_tab_bar == nullptr || ui->begin_tab_item == nullptr || ui->end_tab_item == nullptr || ui->begin_combo == nullptr ||
        ui->end_combo == nullptr || ui->selectable == nullptr || ui->collapsing_header == nullptr || ui->text_link == nullptr ||
        ui->text_disabled == nullptr || ui->text_wrapped == nullptr || ui->set_tooltip == nullptr || ui->input_text_with_hint == nullptr ||
        ui->button_behavior == nullptr || ui->item_add == nullptr || ui->set_active_id == nullptr || ui->clear_active_id == nullptr ||
        ui->keep_alive_id == nullptr || ui->focus_current_window == nullptr || ui->render_arrow == nullptr || ui->get_style_color_vec4 == nullptr ||
        host->io_get_clipboard == nullptr || host->io_set_clipboard == nullptr || host->texture_create == nullptr || host->texture_destroy == nullptr)
    {
        if (out_reason != nullptr)
        {
            *out_reason = "host services version 5 with UI tunnel version 6 are required";
        }
        return DISTIMGUI_PLUGIN_UNSUPPORTED;
    }

#if defined(_WIN32)
    // imgui_rich_md's LaTeX wrapper defers the MicroTeX teardown to std::atexit(); keep the module
    // mapped for the lifetime of the process so the handler stays valid after the loader closes it.
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&PluginInit), &self);
#endif

    PluginState* state = new PluginState();
    state->host = host;
    g_state = state;
    ImGuiTunnel_SetHost(host);

    RichMd::HostServices services;
    services.UploadRgba = &UploadRgba;
    services.Log = &PluginLog;
    RichMd::SetHostServices(services);

    if (host->tunnel_register(host->user, "richmd", kEntries, static_cast<uint32_t>(sizeof(kEntries) / sizeof(kEntries[0]))) != 0)
    {
        g_state = nullptr;
        ImGuiTunnel_SetHost(nullptr);
        delete state;
        if (out_reason != nullptr)
        {
            *out_reason = "tunnel registration failed";
        }
        return DISTIMGUI_PLUGIN_ERROR;
    }
    *out_state = state;
    return DISTIMGUI_PLUGIN_OK;
}

void PluginShutdown(void* state_ptr)
{
    PluginState* state = static_cast<PluginState*>(state_ptr);
    if (state == nullptr)
    {
        return;
    }
    for (std::size_t i = 0; i < state->slots.size(); i++)
    {
        RichSlot* slot = state->slots[i];
        if (slot == nullptr)
        {
            continue;
        }
        if (slot->context != nullptr)
        {
            RichMd::SetCurrentContext(slot->context);
            RichMd::DestroyContext(slot->context);
        }
        delete slot;
    }
    state->slots.clear();
    if (state->host != nullptr && state->host->ui != nullptr && state->host->ui->input_text_clear != nullptr)
    {
        state->host->ui->input_text_clear(state->host->user);
    }
    delete state;
    g_state = nullptr;
    ImGuiTunnel_SetHost(nullptr);
}

const char* PluginManifest()
{
    static const std::string manifest = []()
    {
        distimgui::sdk::Manifest m("richmd", "imgui_rich_md isolated rich markdown renderer", "1.0.0.01", CompilerName());
        m.services(5, 5)
            .capability("widgets", "true")
            .capability("markdown", "true")
            .capability("latex", "true")
            .capability("ui_tunnel", "6")
            .requirement("host_services", "5")
            .widget("richmd", "CreateContext", "", 0, 0, "int", "Creates a rich markdown context inside the plugin; returns its handle")
            .widget("richmd", "CreateContextEx", "int", 1, 1, "int", "Creates a context with option flags; returns its handle")
            .widget("richmd", "DestroyContext", "int", 1, 1, "void", "Destroys a context and frees its textures")
            .widget("richmd", "Render", "int,str", 2, 2, "int", "Renders markdown in the current host window")
            .widget("richmd", "RenderRaw", "int,str", 2, 2, "int", "Renders markdown without unindent or transclusions")
            .widget("richmd", "RenderDocument", "int,str,str", 3, 3, "int", "Renders a document (scroll area, table of contents, search)")
            .widget("richmd", "BeginDocument", "int,str", 2, 2, "int", "Begins a document")
            .widget("richmd", "EndDocument", "int", 1, 1, "void", "Ends a document")
            .widget("richmd", "RenderFolding", "int,str,str,int", 4, 4, "int", "Renders a folding text; returns whether it is open")
            .widget("richmd", "ScrollToHeading", "int,str", 2, 2, "void", "Scrolls the current document to a heading")
            .widget("richmd", "GetHeadingCount", "int", 1, 1, "int", "Number of headings of the last render")
            .widget("richmd", "GetHeadingLevel", "int,int", 2, 2, "int", "Heading level (1..6)")
            .widget("richmd", "GetHeadingY", "int,int,float", 3, 3, "void", "Heading top in content coordinates")
            .widget("richmd", "GetHeadingHidden", "int,int", 2, 2, "int", "Whether the heading is inside a collapsed section")
            .widget("richmd", "GetHeadingText", "int,int,buf", 3, 3, "int", "Heading text without markup")
            .widget("richmd", "GetHeadingSlug", "int,int,buf", 3, 3, "int", "Heading anchor slug")
            .widget("richmd", "SetSelectableTextDefault", "int,int", 2, 2, "void", "Sets whether text can be selected by default")
            .widget("richmd", "SetFoldableHeadings", "int,int", 2, 2, "void", "Sets foldable headings for documents")
            .widget("richmd", "HasLatex", "int", 1, 1, "int", "Whether LaTeX formulas (MicroTeX + FreeType) are available")
            .widget("richmd", "TakeLinkClick", "int,buf", 2, 2, "int", "Pops a clicked link URL into a caller buffer")
            .widget("richmd", "TakeLog", "int,buf", 2, 2, "int", "Pops the last library log message into a caller buffer")
            .widget("richmd", "SetAssetsFolder", "str", 1, 1, "void", "Sets the folder used to read external assets")
            .widget("richmd", "GetVersion", "buf", 1, 1, "int", "imgui_rich_md version string");
        return m.json();
    }();
    return manifest.c_str();
}

const distimgui_plugin_export kExport = {
    sizeof(distimgui_plugin_export),
    DISTIMGUI_PLUGIN_ISOLATION_C_ABI,
    5u,
    5u,
    "richmd",
    "imgui_rich_md isolated rich markdown renderer",
    "1.0.0.01",
#if defined(__clang__)
    "clang " __clang_version__,
#elif defined(__GNUC__)
    "gcc " __VERSION__,
#else
    "unknown",
#endif
    &PluginInit,
    &PluginShutdown,
    nullptr,
    &PluginManifest,
};
}  // namespace

extern "C" DISTIMGUI_PLUGIN_API const distimgui_plugin_export* distimgui_plugin_export_v1(void)
{
    return &kExport;
}
#endif  // DISTRICHMD_DIRECT

#if defined(DISTRICHMD_DIRECT)
namespace DistRichMd
{
int CreateContext()
{
    EnsureState();
    RichSlot* slot = new RichSlot();
    slot->context = RichMd::CreateContext();
    if (slot->context == nullptr)
    {
        delete slot;
        return 0;
    }
    g_state->slots.push_back(slot);
    return static_cast<int>(g_state->slots.size());
}

int CreateContextEx(int flags)
{
    EnsureState();
    RichMd::MarkdownOptions options;
    options.foldableHeadings = (flags & 1) != 0;
    options.selectableText = (flags & 2) == 0;
    options.autolinks = (flags & 4) == 0;
    options.hardSoftBreaks = (flags & 8) != 0;
    options.highlight = (flags & 16) == 0;
    options.subscripts = (flags & 32) != 0;
    options.superscripts = (flags & 64) != 0;
    options.withLatex = (flags & 128) != 0;
    RichSlot* slot = new RichSlot();
    slot->foldable_headings = options.foldableHeadings;
    slot->context = RichMd::CreateContext(options);
    if (slot->context == nullptr)
    {
        delete slot;
        return 0;
    }
    g_state->slots.push_back(slot);
    return static_cast<int>(g_state->slots.size());
}

void DestroyContext(int context)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr)
    {
        return;
    }
    RichMd::SetCurrentContext(slot->context);
    RichMd::DestroyContext(slot->context);
    slot->context = nullptr;
    g_state->slots[static_cast<std::size_t>(context - 1)] = nullptr;
    delete slot;
    RichMd::SetCurrentContext(nullptr);
}

bool Render(int context, const char* markdown)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return false;
    }
    RichMd::SetCurrentContext(slot->context);
    RichMd::Render(markdown != nullptr ? markdown : "");
    return true;
}

bool RenderRaw(int context, const char* markdown)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return false;
    }
    RichMd::SetCurrentContext(slot->context);
    RichMd::RenderRaw(markdown != nullptr ? markdown : "");
    return true;
}

bool RenderDocument(int context, const char* id, const char* markdown)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return false;
    }
    RichMd::DocumentOptions options;
    options.foldableHeadings = slot->foldable_headings;
    RichMd::SetCurrentContext(slot->context);
    RichMd::RenderDocument(id != nullptr && id[0] != '\0' ? id : "##richmd", markdown != nullptr ? markdown : "", ImVec2(0.0f, 0.0f), options);
    return true;
}

bool BeginDocument(int context, const char* id)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return false;
    }
    RichMd::DocumentOptions options;
    options.foldableHeadings = slot->foldable_headings;
    RichMd::SetCurrentContext(slot->context);
    RichMd::BeginDocument(id != nullptr && id[0] != '\0' ? id : "##richmd", ImVec2(0.0f, 0.0f), options);
    return true;
}

void EndDocument(int context)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return;
    }
    RichMd::SetCurrentContext(slot->context);
    RichMd::EndDocument();
}

bool RenderFolding(int context, const char* id, const char* markdown, bool start_folded)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return false;
    }
    RichMd::FoldingTextOptions options;
    options.startFolded = start_folded;
    RichMd::SetCurrentContext(slot->context);
    return RichMd::RenderFolding(id != nullptr && id[0] != '\0' ? id : "##richmd_fold", markdown != nullptr ? markdown : "", options);
}

void ScrollToHeading(int context, const char* title_or_slug)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return;
    }
    RichMd::SetCurrentContext(slot->context);
    RichMd::ScrollToHeading(title_or_slug != nullptr ? title_or_slug : "");
}

int GetHeadingCount(int context)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return 0;
    }
    RichMd::SetCurrentContext(slot->context);
    return static_cast<int>(RichMd::LastRenderHeadings().size());
}

int GetHeadingLevel(int context, int index)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return 0;
    }
    RichMd::SetCurrentContext(slot->context);
    const std::vector<RichMd::Heading>& headings = RichMd::LastRenderHeadings();
    const bool valid = index >= 0 && static_cast<std::size_t>(index) < headings.size();
    return valid ? headings[static_cast<std::size_t>(index)].level : 0;
}

float GetHeadingY(int context, int index)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return 0.0f;
    }
    RichMd::SetCurrentContext(slot->context);
    const std::vector<RichMd::Heading>& headings = RichMd::LastRenderHeadings();
    const bool valid = index >= 0 && static_cast<std::size_t>(index) < headings.size();
    return valid ? headings[static_cast<std::size_t>(index)].y : 0.0f;
}

bool IsHeadingHidden(int context, int index)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return false;
    }
    RichMd::SetCurrentContext(slot->context);
    const std::vector<RichMd::Heading>& headings = RichMd::LastRenderHeadings();
    const bool valid = index >= 0 && static_cast<std::size_t>(index) < headings.size();
    return valid && headings[static_cast<std::size_t>(index)].hidden;
}

std::string GetHeadingText(int context, int index)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return std::string();
    }
    RichMd::SetCurrentContext(slot->context);
    const std::vector<RichMd::Heading>& headings = RichMd::LastRenderHeadings();
    const bool valid = index >= 0 && static_cast<std::size_t>(index) < headings.size();
    return valid ? headings[static_cast<std::size_t>(index)].text : std::string();
}

std::string GetHeadingSlug(int context, int index)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return std::string();
    }
    RichMd::SetCurrentContext(slot->context);
    const std::vector<RichMd::Heading>& headings = RichMd::LastRenderHeadings();
    const bool valid = index >= 0 && static_cast<std::size_t>(index) < headings.size();
    return valid ? headings[static_cast<std::size_t>(index)].slug : std::string();
}

void SetSelectableTextDefault(int context, bool selectable)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return;
    }
    RichMd::SetCurrentContext(slot->context);
    RichMd::SetSelectableTextDefault(selectable);
}

bool HasLatex(int context)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return false;
    }
    RichMd::SetCurrentContext(slot->context);
    return RichMd::HasLatex();
}

void SetFoldableHeadings(int context, bool foldable)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return;
    }
    slot->foldable_headings = foldable;
}

std::string TakeLinkClick(int context)
{
    RichSlot* slot = SlotFromHandle(context);
    if (slot == nullptr || slot->context == nullptr)
    {
        return std::string();
    }
    if (slot->link_clicks > 0)
    {
        slot->link_clicks--;
        const std::string link = slot->last_link;
        if (slot->link_clicks == 0)
        {
            slot->last_link.clear();
        }
        return link;
    }
    return std::string();
}

std::string TakeLog(int context)
{
    if (SlotFromHandle(context) == nullptr || g_state == nullptr)
    {
        return std::string();
    }
    const std::string log = g_state->last_log;
    g_state->last_log.clear();
    return log;
}

void SetAssetsFolder(const char* folder)
{
    RichMd::SetAssetsFolder(folder != nullptr ? folder : "");
}

std::string GetVersion()
{
    return IMGUI_RICHMD_VERSION;
}
}  // namespace DistRichMd

extern "C" DISTIMGUI_PLUGIN_EXPORT int distimgui_richmd_register_tunnel()
{
    EnsureState();
    const distimgui_host_services* host = distimgui_host_services_instance();
    if (host == nullptr || host->tunnel_register == nullptr)
    {
        return 1;
    }
    return host->tunnel_register(host->user, "richmd", kEntries, static_cast<std::uint32_t>(sizeof(kEntries) / sizeof(kEntries[0]))) == 0 ? 0 : 1;
}
#endif
