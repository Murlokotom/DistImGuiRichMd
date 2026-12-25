#pragma once

/**
 * imgui_rich_md as a distimgui isolated widget plugin.
 *
 * The plugin uses the unmodified sources of https://github.com/pthom/imgui_rich_md (and md4c),
 * downloaded at configure time from pinned commits, and talks to the host only through the C ABI
 * from distimgui and the UI tunnel of host services version 5 (UI tunnel version 4): no Dear ImGui
 * source is compiled into the plugin.
 *
 * This header is the host-side abstraction layer: RichMd::Context, Renderer and callbacks stay
 * inside the plugin. Contexts are opaque integer handles; all objects and memory stay inside the
 * plugin. Fonts loaded by the library are registered in the host's font atlas and images are
 * uploaded as host textures.
 *
 *     int md = RichMd::CreateContext();
 *     // in your frame, inside an open host window:
 *     RichMd::RenderDocument(md, "##readme", "# Hello\n\nSome **markdown** text.");
 *     // or, for markdown placed between other widgets:
 *     RichMd::Render(md, "Some *markdown* text.");
 */

#include "imgui.h"

#include "sdk/distimgui_client.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace RichMd
{
inline const char* Module()
{
    return "richmd";
}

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
inline std::string ReadString(const char* function, const int* args, int arg_count)
{
    char stack_buffer[1024];
    char* buffer = stack_buffer;
    std::uint32_t capacity = static_cast<std::uint32_t>(sizeof(stack_buffer));
    std::vector<char> heap_buffer;
    for (int attempt = 0; attempt < 2; attempt++)
    {
        std::vector<int> storage(args, args + arg_count);
        distimgui::client::Call call("richmd", function);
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
    distimgui::client::Call call("richmd", "CreateContext");
    int handle = 0;
    return call.exec(&handle) == DISTIMGUI_CALL_OK ? handle : 0;
}

/** Creates a context with ContextFlags options; returns its handle (0 on failure). */
inline int CreateContextEx(int flags)
{
    distimgui::client::Call call("richmd", "CreateContextEx");
    call.i(&flags);
    int handle = 0;
    return call.exec(&handle) == DISTIMGUI_CALL_OK ? handle : 0;
}

/** Destroys a context and frees the textures it uploaded to the host. */
inline void DestroyContext(int context)
{
    distimgui::client::Call call("richmd", "DestroyContext");
    call.i(&context);
    call.exec();
}

/* ------------------------------------------------------------------ rendering */

/** Renders markdown where it is called, every frame, in the current host window. */
inline bool Render(int context, const char* markdown)
{
    distimgui::client::Call call("richmd", "Render");
    call.i(&context).str(markdown != nullptr ? markdown : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

/** Renders markdown as is (no unindent, no transclusion). */
inline bool RenderRaw(int context, const char* markdown)
{
    distimgui::client::Call call("richmd", "RenderRaw");
    call.i(&context).str(markdown != nullptr ? markdown : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

/** Renders a document (own scroll area, table of contents, search) filling the available space. */
inline bool RenderDocument(int context, const char* id, const char* markdown)
{
    distimgui::client::Call call("richmd", "RenderDocument");
    call.i(&context).str(id != nullptr ? id : "").str(markdown != nullptr ? markdown : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

/** Starts a document spanning several calls in the same frame (EndDocument closes it). */
inline bool BeginDocument(int context, const char* id)
{
    distimgui::client::Call call("richmd", "BeginDocument");
    call.i(&context).str(id != nullptr ? id : "");
    int ok = 0;
    return call.exec(&ok) == DISTIMGUI_CALL_OK && ok != 0;
}

inline void EndDocument(int context)
{
    distimgui::client::Call call("richmd", "EndDocument");
    call.i(&context);
    call.exec();
}

/** Renders a folding text; returns whether it is open. */
inline bool RenderFolding(int context, const char* id, const char* markdown, bool start_folded = false)
{
    int folded = start_folded ? 1 : 0;
    distimgui::client::Call call("richmd", "RenderFolding");
    call.i(&context).str(id != nullptr ? id : "").str(markdown != nullptr ? markdown : "").i(&folded);
    int open = 0;
    return call.exec(&open) == DISTIMGUI_CALL_OK && open != 0;
}

/** Scrolls the current document to a heading (call between BeginDocument and EndDocument). */
inline void ScrollToHeading(int context, const char* title_or_slug)
{
    distimgui::client::Call call("richmd", "ScrollToHeading");
    call.i(&context).str(title_or_slug != nullptr ? title_or_slug : "");
    call.exec();
}

/* ------------------------------------------------------------------ headings of the last render */

inline int GetHeadingCount(int context)
{
    distimgui::client::Call call("richmd", "GetHeadingCount");
    call.i(&context);
    int count = 0;
    return call.exec(&count) == DISTIMGUI_CALL_OK ? count : 0;
}

/** Heading level 1..6 (0 when the index is out of range). */
inline int GetHeadingLevel(int context, int index)
{
    distimgui::client::Call call("richmd", "GetHeadingLevel");
    call.i(&context).i(&index);
    int level = 0;
    return call.exec(&level) == DISTIMGUI_CALL_OK ? level : 0;
}

/** Heading top in content coordinates (0 when the index is out of range). */
inline float GetHeadingY(int context, int index)
{
    float y = 0.0f;
    distimgui::client::Call call("richmd", "GetHeadingY");
    call.i(&context).i(&index).f(&y);
    call.exec();
    return y;
}

/** Whether the heading is inside a collapsed section or a fold. */
inline bool IsHeadingHidden(int context, int index)
{
    distimgui::client::Call call("richmd", "GetHeadingHidden");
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
    distimgui::client::Call call("richmd", "SetSelectableTextDefault");
    call.i(&context).i(&flag);
    call.exec();
}

/** Whether the context can render LaTeX formulas (MicroTeX + FreeType are built in). */
inline bool HasLatex(int context)
{
    distimgui::client::Call call("richmd", "HasLatex");
    call.i(&context);
    int available = 0;
    return call.exec(&available) == DISTIMGUI_CALL_OK && available != 0;
}

/** Sets foldable headings for RenderDocument/BeginDocument on this context. */
inline void SetFoldableHeadings(int context, bool foldable)
{
    int flag = foldable ? 1 : 0;
    distimgui::client::Call call("richmd", "SetFoldableHeadings");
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
    distimgui::client::Call call("richmd", "SetAssetsFolder");
    call.str(folder != nullptr ? folder : "");
    call.exec();
}

inline std::string GetVersion()
{
    return detail::ReadString("GetVersion", nullptr, 0);
}
}  // namespace RichMd
