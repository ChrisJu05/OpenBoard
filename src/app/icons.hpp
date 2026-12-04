/*
 * icons.hpp - Small line icons drawn with the Dear ImGui draw list, in the
 * style of the Lucide icons that Obsidian uses. No icon font is needed.
 */

#ifndef OPENBOARD_ICONS_HEADER_GUARD
#define OPENBOARD_ICONS_HEADER_GUARD

#include "imgui.h"

enum class Icon {
        Select, Hand, Card, Group, Rect, Ellipse, Line, Plus, Minus, Fit, ResetZoom, Undo, Redo, Grid,
        Help, Trash, Palette, ZoomTo, Pencil, Folder, FolderOpen, File, FilePlus, FolderPlus, Refresh,
        ChevronRight, ChevronDown, Close, Sidebar, Gear, Link, Eye, Canvas, Dot, Fill, ArrowRight, Copy
};

// Draws icon centered in the square (center, size) with the given colour.
void draw_icon(ImDrawList* dl, Icon icon, ImVec2 center, float size, ImU32 color);

// A flat icon button like the ones in Obsidian. Returns true when clicked.
bool icon_button(const char* id, Icon icon, float size, bool active = false, const char* tooltip = nullptr,
                 bool enabled = true);

#endif
