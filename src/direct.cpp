#include "distimgui_richmd/richmd.hpp"

#include "direct_bridge.h"

namespace RichMd
{
int CreateContext()
{
    return DistRichMd::CreateContext();
}

int CreateContextEx(int flags)
{
    return DistRichMd::CreateContextEx(flags);
}

void DestroyContext(int context)
{
    DistRichMd::DestroyContext(context);
}

bool Render(int context, const char* markdown)
{
    return DistRichMd::Render(context, markdown);
}

bool RenderRaw(int context, const char* markdown)
{
    return DistRichMd::RenderRaw(context, markdown);
}

bool RenderDocument(int context, const char* id, const char* markdown)
{
    return DistRichMd::RenderDocument(context, id, markdown);
}

bool BeginDocument(int context, const char* id)
{
    return DistRichMd::BeginDocument(context, id);
}

void EndDocument(int context)
{
    DistRichMd::EndDocument(context);
}

bool RenderFolding(int context, const char* id, const char* markdown, bool start_folded)
{
    return DistRichMd::RenderFolding(context, id, markdown, start_folded);
}

void ScrollToHeading(int context, const char* title_or_slug)
{
    DistRichMd::ScrollToHeading(context, title_or_slug);
}

int GetHeadingCount(int context)
{
    return DistRichMd::GetHeadingCount(context);
}

int GetHeadingLevel(int context, int index)
{
    return DistRichMd::GetHeadingLevel(context, index);
}

float GetHeadingY(int context, int index)
{
    return DistRichMd::GetHeadingY(context, index);
}

bool IsHeadingHidden(int context, int index)
{
    return DistRichMd::IsHeadingHidden(context, index);
}

std::string GetHeadingText(int context, int index)
{
    return DistRichMd::GetHeadingText(context, index);
}

std::string GetHeadingSlug(int context, int index)
{
    return DistRichMd::GetHeadingSlug(context, index);
}

void SetSelectableTextDefault(int context, bool selectable)
{
    DistRichMd::SetSelectableTextDefault(context, selectable);
}

bool HasLatex(int context)
{
    return DistRichMd::HasLatex(context);
}

void SetFoldableHeadings(int context, bool foldable)
{
    DistRichMd::SetFoldableHeadings(context, foldable);
}

std::string TakeLinkClick(int context)
{
    return DistRichMd::TakeLinkClick(context);
}

std::string TakeLog(int context)
{
    return DistRichMd::TakeLog(context);
}

void SetAssetsFolder(const char* folder)
{
    DistRichMd::SetAssetsFolder(folder);
}

std::string GetVersion()
{
    return DistRichMd::GetVersion();
}
}  // namespace RichMd
