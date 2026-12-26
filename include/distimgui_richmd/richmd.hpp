#pragma once

/**
 * imgui_rich_md as a distimgui widget plugin.
 *
 * One public header for the three plugin modes, selected by a compile definition:
 *
 *   - DISTIMGUIRICHMD_STATIC: links the static plugin archive into the executable; the plugin
 *     uses the host's Dear ImGui directly (same compiler/CRT/ABI as the host).
 *   - DISTIMGUIRICHMD_SHARED: links the plugin DLL import library; the plugin uses the host's
 *     shared Dear ImGui runtime (host must be SINGLE_SHARED or SEPARATED_SHARED).
 *   - DISTIMGUIRICHMD_IPLUGIN (also the default when no mode macro is defined): the plugin is
 *     isolated behind the C ABI and the host UI tunnel; calls are no-ops/defaults when the plugin
 *     is not loaded. Works with every host packing mode.
 *
 * The plugin uses the unmodified sources of https://github.com/pthom/imgui_rich_md (and md4c).
 * RichMd::Context, Renderer and callbacks stay inside the plugin: contexts are opaque integer
 * handles and all objects and memory stay inside the plugin. Fonts are registered in the host's
 * font atlas and images are uploaded as host textures.
 *
 *     int md = RichMd::CreateContext();
 *     // in your frame, inside an open host window:
 *     RichMd::RenderDocument(md, "##readme", "# Hello\n\nSome **markdown** text.");
 *     // or, for markdown placed between other widgets:
 *     RichMd::Render(md, "Some *markdown* text.");
 *
 * Available()/Initialize()/Shutdown() are lifecycle hooks: always true/no-ops in STATIC/SHARED;
 * in IPLUGIN they check whether the plugin module is loaded.
 */

#if (defined(DISTIMGUIRICHMD_STATIC) && defined(DISTIMGUIRICHMD_SHARED)) || (defined(DISTIMGUIRICHMD_STATIC) && defined(DISTIMGUIRICHMD_IPLUGIN)) || \
    (defined(DISTIMGUIRICHMD_SHARED) && defined(DISTIMGUIRICHMD_IPLUGIN))
#error "define at most one of DISTIMGUIRICHMD_STATIC, DISTIMGUIRICHMD_SHARED, DISTIMGUIRICHMD_IPLUGIN"
#endif
#if defined(DISTIMGUIRICHMD_STATIC) || defined(DISTIMGUIRICHMD_SHARED)
#define DISTIMGUIRICHMD_DIRECT 1
#endif
#if !defined(DISTIMGUIRICHMD_DIRECT) && !defined(DISTIMGUIRICHMD_IPLUGIN)
#define DISTIMGUIRICHMD_IPLUGIN 1
#endif

#include "imgui.h"

#if defined(DISTIMGUIRICHMD_DIRECT)
#include "tunnel/distimgui_tunnel.h"
#else
#include "sdk/distimgui_client.hpp"
#endif

#include <cstdint>
#include <string>
#include <vector>

#if defined(DISTIMGUIRICHMD_DIRECT)
extern "C" int distimgui_richmd_invoke(const char* function, distimgui_arg* args, std::uint32_t count, std::int32_t* result);
#endif

namespace RichMd
{
inline const char* Module()
{
    return "richmd";
}

/** True when the plugin is ready to be called (direct modes) or loaded (IPLUGIN). */
inline bool Available()
{
#if defined(DISTIMGUIRICHMD_DIRECT)
    return true;
#else
    distimgui_signature signature = {};
    return distimgui_call_describe("richmd", "CreateContext", &signature) == DISTIMGUI_CALL_OK;
#endif
}

/** Lifecycle hook: no-op (returns true) in STATIC/SHARED; checks the loaded module in IPLUGIN. */
inline bool Initialize()
{
#if defined(DISTIMGUIRICHMD_DIRECT)
    return true;
#else
    return Available();
#endif
}

/** Lifecycle hook: no-op in all modes (the library stays loaded). */
inline void Shutdown() {}

/** Options of CreateContextEx (MarkdownOptions fields that are fixed when a context is created). */
enum ContextFlags
{
    ContextFlag_None = 0,
    ContextFlag_FoldableHeadings = 1 << 0,
    ContextFlag_NoSelectableText = 1 << 1,
    ContextFlag_NoAutolinks = 1 << 2,
    ContextFlag_HardSoftBreaks = 1 << 3,
    ContextFlag_NoHighlight = 1 << 4,
    ContextFlag_Subscripts = 1 << 5,
    ContextFlag_Superscripts = 1 << 6,
    ContextFlag_WithLatex = 1 << 7,
};

namespace detail
{
class Call
{
public:
#if defined(DISTIMGUIRICHMD_DIRECT)
    Call(const char* /*module*/, const char* function)
        : function_(function)
    {
    }
    Call& i(int* value)
    {
        return Push(DISTIMGUI_ARG_INT, value, 0u, 0u);
    }
    Call& f(float* value)
    {
        return Push(DISTIMGUI_ARG_FLOAT, value, 0u, 0u);
    }
    Call& d(double* value)
    {
        return Push(DISTIMGUI_ARG_DOUBLE, value, 0u, 0u);
    }
    Call& b(int* value)
    {
        return Push(DISTIMGUI_ARG_BOOL, value, 0u, 0u);
    }
    Call& str(const char* value)
    {
        return Push(DISTIMGUI_ARG_STR, const_cast<char*>(value), 0u, 0u);
    }
    Call& buf(char* value, std::uint32_t capacity)
    {
        return Push(DISTIMGUI_ARG_BUF, value, 0u, capacity);
    }
    Call& v2(float* value)
    {
        return Push(DISTIMGUI_ARG_VEC2, value, 0u, 0u);
    }
    Call& v4(float* value)
    {
        return Push(DISTIMGUI_ARG_VEC4, value, 0u, 0u);
    }
    Call& floats(float* value, std::uint32_t count)
    {
        return Push(DISTIMGUI_ARG_FLOATS, value, count, 0u);
    }
    Call& doubles(double* value, std::uint32_t count)
    {
        return Push(DISTIMGUI_ARG_DOUBLES, value, count, 0u);
    }
    Call& ints(int* value, std::uint32_t count)
    {
        return Push(DISTIMGUI_ARG_INTS, value, count, 0u);
    }
    Call& ptr(void* value)
    {
        return Push(DISTIMGUI_ARG_PTR, value, 0u, 0u);
    }
    int exec(int* result = nullptr)
    {
        return distimgui_richmd_invoke(function_, args_.empty() ? nullptr : args_.data(), static_cast<std::uint32_t>(args_.size()), result);
    }
    const char* error() const
    {
        return "direct plugin call failed";
    }
    static int describe(const char*, const char*, distimgui_signature*)
    {
        return DISTIMGUI_CALL_OK;
    }

private:
    Call& Push(std::uint32_t kind, void* value, std::uint32_t count, std::uint32_t capacity)
    {
        distimgui_arg arg = {};
        arg.kind = kind;
        arg.count = count;
        arg.value = value;
        arg.capacity = capacity;
        args_.push_back(arg);
        return *this;
    }
    const char* function_;
    std::vector<distimgui_arg> args_;
#else
    Call(const char* module, const char* function)
        : call_(module, function)
    {
    }
    Call& i(int* value)
    {
        call_.i(value);
        return *this;
    }
    Call& f(float* value)
    {
        call_.f(value);
        return *this;
    }
    Call& d(double* value)
    {
        call_.d(value);
        return *this;
    }
    Call& b(int* value)
    {
        call_.b(value);
        return *this;
    }
    Call& str(const char* value)
    {
        call_.str(value);
        return *this;
    }
    Call& buf(char* value, std::uint32_t capacity)
    {
        call_.buf(value, capacity);
        return *this;
    }
    Call& v2(float* value)
    {
        call_.v2(value);
        return *this;
    }
    Call& v4(float* value)
    {
        call_.v4(value);
        return *this;
    }
    Call& floats(float* value, std::uint32_t count)
    {
        call_.floats(value, count);
        return *this;
    }
    Call& doubles(double* value, std::uint32_t count)
    {
        call_.doubles(value, count);
        return *this;
    }
    Call& ints(int* value, std::uint32_t count)
    {
        call_.ints(value, count);
        return *this;
    }
    Call& ptr(void* value)
    {
        call_.ptr(value);
        return *this;
    }
    int exec(int* result = nullptr)
    {
        return call_.exec(result);
    }
    const char* error() const
    {
        return call_.error();
    }
    static int describe(const char* module, const char* function, distimgui_signature* out)
    {
        return distimgui::client::Call::describe(module, function, out);
    }

private:
    distimgui::client::Call call_;
#endif
};

inline std::string ReadString(const char* function, const int* args, int arg_count)
{
    char stack_buffer[1024];
    char* buffer = stack_buffer;
    std::uint32_t capacity = static_cast<std::uint32_t>(sizeof(stack_buffer));
    std::vector<char> heap_buffer;
    for (int attempt = 0; attempt < 2; attempt++)
    {
        std::vector<int> storage(args, args + arg_count);
        ::RichMd::detail::Call call("richmd", function);
        for (int i = 0; i < arg_count; ++i)
        {
            call.i(&storage[static_cast<std::size_t>(i)]);
        }
        call.buf(buffer, capacity);
        int length = 0;
        if (call.exec(&length) != DISTIMGUI_CALL_OK || length < 0)
        {
            return std::string();
        }
        if (length < static_cast<int>(capacity))
        {
            return std::string(buffer, static_cast<std::size_t>(length));
        }
        heap_buffer.assign(static_cast<std::size_t>(length) + 1u, '\0');
        buffer = heap_buffer.data();
        capacity = static_cast<std::uint32_t>(heap_buffer.size());
    }
    return std::string();
}
}  // namespace detail

/* ------------------------------------------------------------------ contexts */

/** Creates a context with default options; returns its handle (0 on failure). */
inline int CreateContext()
{
    ::RichMd::detail::Call call("richmd", "CreateContext");
    int handle = 0;
    return call.exec(&handle) == DISTIMGUI_CALL_OK ? handle : 0;
}

/** Creates a context with ContextFlags options; returns its handle (0 on failure). */
inline int CreateContextEx(int flags)
{
    ::RichMd::detail::Call call("richmd", "CreateContextEx");
    call.i(&flags);
    int handle = 0;
    return call.exec(&handle) == DISTIMGUI_CALL_OK ? handle : 0;
}

/** Destroys a context and frees the textures it uploaded to the host. */
inline void DestroyContext(int context)
{
    ::RichMd::detail::Call call("richmd", "DestroyContext");
    call.i(&context);
    call.exec();
}

/* ------------------------------------------------------------------ rendering */

/** Renders markdown where it is called, every frame, in the current host window. */
inline bool Render(int context, const char* markdown)
{
    ::RichMd::detail::Call call("richmd", "Render");
    call.i(&context).str(markdown != nullptr ? markdown : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

/** Renders markdown as is (no unindent, no transclusion). */
inline bool RenderRaw(int context, const char* markdown)
{
    ::RichMd::detail::Call call("richmd", "RenderRaw");
    call.i(&context).str(markdown != nullptr ? markdown : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

/** Renders a document (own scroll area, table of contents, search) filling the available space. */
inline bool RenderDocument(int context, const char* id, const char* markdown)
{
    ::RichMd::detail::Call call("richmd", "RenderDocument");
    call.i(&context).str(id != nullptr ? id : "").str(markdown != nullptr ? markdown : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

/** Starts a document spanning several calls in the same frame (EndDocument closes it). */
inline bool BeginDocument(int context, const char* id)
{
    ::RichMd::detail::Call call("richmd", "BeginDocument");
    call.i(&context).str(id != nullptr ? id : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline void EndDocument(int context)
{
    ::RichMd::detail::Call call("richmd", "EndDocument");
    call.i(&context);
    call.exec();
}

/** Renders a folding text; returns whether it is open. */
inline bool RenderFolding(int context, const char* id, const char* markdown, bool start_folded = false)
{
    int folded = start_folded ? 1 : 0;
    ::RichMd::detail::Call call("richmd", "RenderFolding");
    call.i(&context).str(id != nullptr ? id : "").str(markdown != nullptr ? markdown : "").i(&folded);
    int open = 0;
    return call.exec(&open) == DISTIMGUI_CALL_OK && open != 0;
}

/** Scrolls the current document to a heading (call between BeginDocument and EndDocument). */
inline void ScrollToHeading(int context, const char* title_or_slug)
{
    ::RichMd::detail::Call call("richmd", "ScrollToHeading");
    call.i(&context).str(title_or_slug != nullptr ? title_or_slug : "");
    call.exec();
}

/* ------------------------------------------------------------------ headings of the last render */

inline int GetHeadingCount(int context)
{
    ::RichMd::detail::Call call("richmd", "GetHeadingCount");
    call.i(&context);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

/** Heading level 1..6 (0 when the index is out of range). */
inline int GetHeadingLevel(int context, int index)
{
    ::RichMd::detail::Call call("richmd", "GetHeadingLevel");
    call.i(&context).i(&index);
    int level = 0;
    return call.exec(&level) == DISTIMGUI_CALL_OK ? level : 0;
}

/** Heading top in content coordinates (0 when the index is out of range). */
inline float GetHeadingY(int context, int index)
{
    float y = 0.0f;
    ::RichMd::detail::Call call("richmd", "GetHeadingY");
    call.i(&context).i(&index).f(&y);
    call.exec();
    return y;
}

/** Whether the heading is inside a collapsed section or a fold. */
inline bool IsHeadingHidden(int context, int index)
{
    ::RichMd::detail::Call call("richmd", "GetHeadingHidden");
    call.i(&context).i(&index);
    int hidden = 0;
    return call.exec(&hidden) == DISTIMGUI_CALL_OK && hidden != 0;
}

inline std::string GetHeadingText(int context, int index)
{
    int args[] = {context, index};
    return detail::ReadString("GetHeadingText", args, 2);
}

inline std::string GetHeadingSlug(int context, int index)
{
    int args[] = {context, index};
    return detail::ReadString("GetHeadingSlug", args, 2);
}

/* ------------------------------------------------------------------ options, links, log, assets */

/** Sets whether rendered text can be selected by default. */
inline void SetSelectableTextDefault(int context, bool selectable)
{
    int flag = selectable ? 1 : 0;
    ::RichMd::detail::Call call("richmd", "SetSelectableTextDefault");
    call.i(&context).i(&flag);
    call.exec();
}

/** Whether the context can render LaTeX formulas (MicroTeX + FreeType are built in). */
inline bool HasLatex(int context)
{
    ::RichMd::detail::Call call("richmd", "HasLatex");
    call.i(&context);
    int available = 0;
    return call.exec(&available) == DISTIMGUI_CALL_OK && available != 0;
}

/** Sets foldable headings for RenderDocument/BeginDocument on this context. */
inline void SetFoldableHeadings(int context, bool foldable)
{
    int flag = foldable ? 1 : 0;
    ::RichMd::detail::Call call("richmd", "SetFoldableHeadings");
    call.i(&context).i(&flag);
    call.exec();
}

/** Returns a clicked link URL and clears it (empty when none was clicked). */
inline std::string TakeLinkClick(int context)
{
    int args[] = {context};
    return detail::ReadString("TakeLinkClick", args, 1);
}

/** Returns the last library log message and clears it. */
inline std::string TakeLog(int context)
{
    int args[] = {context};
    return detail::ReadString("TakeLog", args, 1);
}

/** Folder where the default asset reader looks for files not embedded in the plugin. */
inline void SetAssetsFolder(const char* folder)
{
    ::RichMd::detail::Call call("richmd", "SetAssetsFolder");
    call.str(folder != nullptr ? folder : "");
    call.exec();
}

inline std::string GetVersion()
{
    return detail::ReadString("GetVersion", nullptr, 0);
}
}  // namespace RichMd
