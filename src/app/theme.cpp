/*
 * theme.cpp - Dear ImGui style that matches the dark theme of Obsidian.
 */

#include "theme.hpp"

namespace theme {

void apply_imgui_style(float scale)
{
        ImGuiStyle& s = ImGui::GetStyle();
        s = ImGuiStyle();

        s.WindowPadding = ImVec2(8, 8);
        s.FramePadding = ImVec2(8, 5);
        s.ItemSpacing = ImVec2(6, 4);
        s.ItemInnerSpacing = ImVec2(6, 4);
        s.CellPadding = ImVec2(6, 3);
        s.IndentSpacing = 16;
        s.ScrollbarSize = 10;
        s.GrabMinSize = 10;

        s.WindowBorderSize = 0;
        s.ChildBorderSize = 0;
        s.PopupBorderSize = 1;
        s.FrameBorderSize = 0;

        s.WindowRounding = 8;
        s.ChildRounding = 6;
        s.FrameRounding = 5;
        s.PopupRounding = 8;
        s.ScrollbarRounding = 6;
        s.GrabRounding = 4;
        s.TabRounding = 6;
        s.WindowMenuButtonPosition = ImGuiDir_None;
        s.SeparatorTextBorderSize = 1;

        ImVec4* c = s.Colors;
        c[ImGuiCol_Text] = im4(text_normal);
        c[ImGuiCol_TextDisabled] = im4(text_faint);
        c[ImGuiCol_WindowBg] = im4(bg_secondary);
        c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_PopupBg] = im4(rgb(0x2a, 0x2a, 0x2a));
        c[ImGuiCol_Border] = im4(rgb(0x3f, 0x3f, 0x3f));
        c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_FrameBg] = im4(rgb(0x1e, 0x1e, 0x1e));
        c[ImGuiCol_FrameBgHovered] = im4(rgb(0x2b, 0x2b, 0x2b));
        c[ImGuiCol_FrameBgActive] = im4(rgb(0x30, 0x30, 0x30));
        c[ImGuiCol_TitleBg] = im4(bg_secondary);
        c[ImGuiCol_TitleBgActive] = im4(bg_secondary);
        c[ImGuiCol_TitleBgCollapsed] = im4(bg_secondary);
        c[ImGuiCol_MenuBarBg] = im4(bg_secondary);
        c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_ScrollbarGrab] = im4(rgb(0xff, 0xff, 0xff, 0.12f));
        c[ImGuiCol_ScrollbarGrabHovered] = im4(rgb(0xff, 0xff, 0xff, 0.20f));
        c[ImGuiCol_ScrollbarGrabActive] = im4(rgb(0xff, 0xff, 0xff, 0.28f));
        c[ImGuiCol_CheckMark] = im4(accent);
        c[ImGuiCol_SliderGrab] = im4(accent);
        c[ImGuiCol_SliderGrabActive] = im4(accent_hover);
        c[ImGuiCol_Button] = im4(rgb(0x36, 0x36, 0x36));
        c[ImGuiCol_ButtonHovered] = im4(rgb(0x40, 0x40, 0x40));
        c[ImGuiCol_ButtonActive] = im4(rgb(0x4a, 0x4a, 0x4a));
        c[ImGuiCol_Header] = im4(bg_modifier_active);
        c[ImGuiCol_HeaderHovered] = im4(bg_modifier_hover);
        c[ImGuiCol_HeaderActive] = im4(bg_modifier_active);
        c[ImGuiCol_Separator] = im4(border);
        c[ImGuiCol_SeparatorHovered] = im4(accent);
        c[ImGuiCol_SeparatorActive] = im4(accent);
        c[ImGuiCol_ResizeGrip] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_ResizeGripHovered] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_ResizeGripActive] = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_Tab] = im4(bg_secondary);
        c[ImGuiCol_TabHovered] = im4(rgb(0x30, 0x30, 0x30));
        c[ImGuiCol_TabSelected] = im4(bg_primary);
        c[ImGuiCol_TextSelectedBg] = im4(rgb(0x8a, 0x5c, 0xf5, 0.35f));
        c[ImGuiCol_DragDropTarget] = im4(accent);
        c[ImGuiCol_NavCursor] = im4(accent);
        c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.45f);

        s.ScaleAllSizes(scale);
        s.FontScaleDpi = scale;
}

} // namespace theme
