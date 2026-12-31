#pragma once

#include <string>

namespace DistRichMd
{
int CreateContext();
int CreateContextEx(int flags);
void DestroyContext(int context);
bool Render(int context, const char* markdown);
bool RenderRaw(int context, const char* markdown);
bool RenderDocument(int context, const char* id, const char* markdown);
bool BeginDocument(int context, const char* id);
void EndDocument(int context);
bool RenderFolding(int context, const char* id, const char* markdown, bool start_folded);
void ScrollToHeading(int context, const char* title_or_slug);
int GetHeadingCount(int context);
int GetHeadingLevel(int context, int index);
float GetHeadingY(int context, int index);
bool IsHeadingHidden(int context, int index);
std::string GetHeadingText(int context, int index);
std::string GetHeadingSlug(int context, int index);
void SetSelectableTextDefault(int context, bool selectable);
bool HasLatex(int context);
void SetFoldableHeadings(int context, bool foldable);
std::string TakeLinkClick(int context);
std::string TakeLog(int context);
void SetAssetsFolder(const char* folder);
std::string GetVersion();
}  // namespace DistRichMd
