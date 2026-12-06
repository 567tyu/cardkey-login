#pragma once

#include <atomic>

#include "imgui.h"

namespace ui
{
    extern std::atomic<bool> g_showComponents;

    // 触摸点指示（保留接口，新界面直接读 ImGui IO）
    void SetTouchPos(float x, float y, int action);

    // 启动脚本传入的附加路径（保留接口）
    void SetScriptPath(const char *path);

    void BuildOverlay(float s, ImTextureID demoTexture, ImVec2 *panelPos,
                      bool *closeRequested, ImVec2 displaySize);

    // 预览/调试用：模拟输入
    void DebugType(const char *utf8);
    void DebugClear();
    void DebugSubmit();
    void DebugSetKeyboard(bool show);
}
