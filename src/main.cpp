// 中文 ImGui 悬浮覆盖层（原生可执行文件版，无需 APK）
// 用法：./imgui_cn [字体路径] [图片路径]
// 依赖 root / shell 权限（创建 Surface、读取 /dev/input）。

#include <android/log.h>
#include <android/native_window.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "ANativeWindowCreator.h"
#include "touch.h"
#include "scan.h"
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "stb_image.h"
#include "ui.h"

// ANativeWindowCreator 内部按系统大版本走不同的 libgui 调用
size_t android::anative_window_creator::detail::compat::SystemVersion = 13;

#define LOG_TAG "CardLogin"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace
{
    std::atomic<bool> g_running{true};

    void OnSignal(int)
    {
        g_running = false;
    }

    bool FileExists(const char *path)
    {
        return path && access(path, R_OK) == 0;
    }

    GLuint LoadTexture(const char *path, int *outW, int *outH)
    {
        if (!FileExists(path))
            return 0;

        FILE *file = fopen(path, "rb");
        if (!file)
            return 0;
        fseek(file, 0, SEEK_END);
        long size = ftell(file);
        fseek(file, 0, SEEK_SET);
        if (size <= 0)
        {
            fclose(file);
            return 0;
        }
        unsigned char *buffer = (unsigned char *)malloc(size);
        fread(buffer, 1, size, file);
        fclose(file);

        int w = 0, h = 0, channels = 0;
        unsigned char *pixels = stbi_load_from_memory(buffer, (int)size, &w, &h, &channels, 4);
        free(buffer);
        if (!pixels)
            return 0;

        GLuint tex = 0;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        stbi_image_free(pixels);
        if (outW)
            *outW = w;
        if (outH)
            *outH = h;
        return tex;
    }

    void SetupStyle(float s)
    {
        ImGuiStyle &style = ImGui::GetStyle();
        style.WindowPadding = ImVec2(20 * s, 18 * s);
        style.FramePadding = ImVec2(12 * s, 8 * s);
        style.ItemSpacing = ImVec2(10 * s, 8 * s);
        style.ItemInnerSpacing = ImVec2(8 * s, 6 * s);
        style.FrameRounding = 10 * s;
        style.GrabRounding = 8 * s;
        style.WindowRounding = 24 * s;
        style.ChildRounding = 10 * s;
        style.PopupRounding = 10 * s;
        style.ScrollbarRounding = 8 * s;
        style.WindowBorderSize = 0.0f;
        style.FrameBorderSize = 0.0f;

        style.Colors[ImGuiCol_Text] = ImVec4(0.91f, 0.94f, 0.99f, 1.0f);
        style.Colors[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.60f, 0.70f, 1.0f);
        style.Colors[ImGuiCol_WindowBg] = ImVec4(0.055f, 0.063f, 0.086f, 0.955f);
        style.Colors[ImGuiCol_Border] = ImVec4(1, 1, 1, 0.08f);
        style.Colors[ImGuiCol_FrameBg] = ImVec4(0.14f, 0.16f, 0.22f, 1.0f);
        style.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.18f, 0.21f, 0.28f, 1.0f);
        style.Colors[ImGuiCol_FrameBgActive] = ImVec4(0.22f, 0.26f, 0.35f, 1.0f);
        style.Colors[ImGuiCol_Button] = ImVec4(0.25f, 0.40f, 0.82f, 1.0f);
        style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.33f, 0.50f, 0.95f, 1.0f);
        style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.20f, 0.33f, 0.70f, 1.0f);
        style.Colors[ImGuiCol_PlotHistogram] = ImVec4(0.25f, 0.84f, 0.70f, 1.0f);
        style.Colors[ImGuiCol_Separator] = ImVec4(1, 1, 1, 0.08f);
    }

    void LoadChineseFont(const char *preferred, float fontSize)
    {
        ImGuiIO &io = ImGui::GetIO();

        // 常用汉字 + 中文标点
        static ImVector<ImWchar> ranges;
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
        static const ImWchar cjk[] = {0x3000, 0x303F, 0x4E00, 0x9FA5, 0xFF00, 0xFFEF, 0};
        builder.AddRanges(cjk);
        builder.AddText("绘制组件开关文字图片按钮进度已点击次其它应用图标文本运行中正在标记个控件"
                        "中文悬浮标题栏移动打开后开始下面的关闭状态只保留这会在屏幕上同时每外围自动描一条方框"
                        "你好世界渲染生效思源黑体子集点我试试覆盖之上拖动退出返回键"
                        "·，。！：；（）【】、—…“”‘’");
        builder.BuildRanges(&ranges);

        const char *candidates[] = {
            preferred,
            "/data/local/tmp/font_sc.ttf",
            "/data/local/tmp/font.ttf",
            "/system/fonts/NotoSansSC-Regular.otf",
            "/system/fonts/NotoSansCJK-Regular.ttc",
            "/system/fonts/NotoSansCJKsc-Regular.otf",
        };

        for (const char *path : candidates)
        {
            if (!FileExists(path))
                continue;

            ImFontConfig cfg;
            cfg.OversampleH = 2;
            cfg.OversampleV = 2;
            cfg.PixelSnapH = true;
            // .ttc 里 index 2 是简体中文
            size_t len = strlen(path);
            if (len > 4 && strcmp(path + len - 4, ".ttc") == 0)
                cfg.FontNo = 2;

            ImFont *font = io.Fonts->AddFontFromFileTTF(path, fontSize, &cfg, ranges.Data);
            if (font)
            {
                io.FontDefault = font;
                LOGI("中文字体已加载: %s (%.1fpx, %d 字形)", path, fontSize, font->Glyphs.Size);
                io.Fonts->Build();
                return;
            }
            LOGE("字体加载失败: %s", path);
        }

        LOGE("未找到中文字体，回退到默认字体（中文会显示为方块）");
        io.Fonts->AddFontDefault();
    }

    bool InitEgl(ANativeWindow *window, EGLDisplay *display, EGLSurface *surface, EGLContext *context)
    {
        *display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (*display == EGL_NO_DISPLAY)
            return false;
        if (eglInitialize(*display, nullptr, nullptr) != EGL_TRUE)
            return false;

        const EGLint configAttribs[] = {
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_RED_SIZE, 8,
            EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8,
            EGL_ALPHA_SIZE, 8,
            EGL_DEPTH_SIZE, 0,
            EGL_STENCIL_SIZE, 0,
            EGL_SAMPLE_BUFFERS, 0,
            EGL_NONE};

        EGLConfig config = nullptr;
        EGLint numConfigs = 0;
        if (eglChooseConfig(*display, configAttribs, &config, 1, &numConfigs) != EGL_TRUE || numConfigs == 0)
        {
            LOGE("eglChooseConfig 失败 %d", eglGetError());
            return false;
        }

        EGLint visualId = 0;
        eglGetConfigAttrib(*display, config, EGL_NATIVE_VISUAL_ID, &visualId);
        ANativeWindow_setBuffersGeometry(window, 0, 0, visualId);

        *surface = eglCreateWindowSurface(*display, config, window, nullptr);
        if (*surface == EGL_NO_SURFACE)
        {
            LOGE("eglCreateWindowSurface 失败 %d", eglGetError());
            return false;
        }

        const EGLint contextAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        *context = eglCreateContext(*display, config, EGL_NO_CONTEXT, contextAttribs);
        if (*context == EGL_NO_CONTEXT)
        {
            LOGE("eglCreateContext 失败 %d", eglGetError());
            return false;
        }

        if (eglMakeCurrent(*display, *surface, *surface, *context) != EGL_TRUE)
        {
            LOGE("eglMakeCurrent 失败 %d", eglGetError());
            return false;
        }
        return true;
    }
} // namespace

int main(int argc, char **argv)
{
    signal(SIGINT, OnSignal);
    signal(SIGTERM, OnSignal);

    // 系统大版本，决定 libgui 的调用方式
    {
        char release[PROP_VALUE_MAX] = {0};
        if (__system_property_get("ro.build.version.release", release) > 0)
        {
            int major = atoi(release);
            if (major >= 5)
                android::anative_window_creator::detail::compat::SystemVersion = (size_t)major;
        }
    }

    const char *fontPath = argc > 1 ? argv[1] : "/data/local/tmp/font_sc.ttf";
    const char *scriptPath = argc > 2 ? argv[2] : "/data/local/tmp/imgui_netctl.sh";

    auto displayInfo = android::ANativeWindowCreator::GetDisplayInfo();
    if (displayInfo.width <= 0 || displayInfo.height <= 0)
    {
        displayInfo.width = 1080;
        displayInfo.height = 2400;
        displayInfo.theta = 0;
        LOGE("获取屏幕信息失败，使用默认 1080x2400");
    }
    LOGI("屏幕: %dx%d theta=%d", displayInfo.width, displayInfo.height, displayInfo.theta);

    ui::SetScriptPath(scriptPath);

    ANativeWindow *window = android::ANativeWindowCreator::Create({.name = "CardLogin",
                                                                  .width = displayInfo.width,
                                                                  .height = displayInfo.height,
                                                                  .skipScreenshot = false});
    if (!window)
    {
        LOGE("创建 Surface 失败：需要 root / shell 权限运行");
        return 1;
    }

    EGLDisplay display = EGL_NO_DISPLAY;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLContext context = EGL_NO_CONTEXT;
    if (!InitEgl(window, &display, &surface, &context))
    {
        LOGE("EGL 初始化失败");
        android::ANativeWindowCreator::Destroy(window);
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    io.BackendPlatformName = "imgui_surface_android";

    const int width = displayInfo.width;
    const int height = displayInfo.height;
    float scale = (float)std::min(width, height) / 400.0f;
    scale = std::max(1.8f, std::min(scale, 4.6f));

    SetupStyle(scale);
    float fontPx = 46.0f; // 按最大字号烘焙，小字缩放着画更清晰
    LoadChineseFont(fontPath, fontPx);

    if (!ImGui_ImplOpenGL3_Init("#version 300 es"))
    {
        LOGE("ImGui OpenGL3 初始化失败");
        return 1;
    }

    GLuint demoTex = 0;

    ImVec2 panelPos(-1.0f, -1.0f); // 由 UI 层按灵动岛初始化位置
    bool closeRequested = false;

    // 触摸输入线程（直接读 /dev/input）
    struct TouchPoint
    {
        int action;
        int x;
        int y;
    };
    std::mutex queueMutex;
    std::deque<TouchPoint> touchQueue;
    std::thread inputThread([&]
                            {
        TouchReader reader;
        if (!reader.Init())
        {
            LOGE("触摸读取初始化失败，按钮/开关将无法交互");
            return;
        }
        TouchReader::Event event{};
        while (g_running.load())
        {
            if (!reader.Read(width, height, displayInfo.theta, &event))
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            std::lock_guard<std::mutex> lock(queueMutex);
            if (touchQueue.size() > 128)
                touchQueue.pop_front();
            touchQueue.push_back(TouchPoint{event.action, event.x, event.y});
        } });

    auto last = std::chrono::steady_clock::now();

    while (g_running.load() && !closeRequested)
    {
        {
            std::lock_guard<std::mutex> lock(queueMutex);
            for (const auto &event : touchQueue)
            {
                io.AddMousePosEvent((float)event.x, (float)event.y);
                ui::SetTouchPos((float)event.x, (float)event.y, event.action);
                if (event.action == 0)
                    io.AddMouseButtonEvent(0, true);
                else if (event.action == 2)
                    io.AddMouseButtonEvent(0, false);
            }
            touchQueue.clear();
        }

        ImGui_ImplOpenGL3_NewFrame();

        auto now = std::chrono::steady_clock::now();
        io.DeltaTime = std::chrono::duration<float>(now - last).count();
        if (io.DeltaTime <= 0.0f || io.DeltaTime > 0.25f)
            io.DeltaTime = 1.0f / 60.0f;
        last = now;
        io.DisplaySize = ImVec2((float)width, (float)height);
        io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);

        ImGui::NewFrame();
        ui::BuildOverlay(scale, (ImTextureID)(intptr_t)demoTex, &panelPos, &closeRequested, ImVec2((float)width, (float)height));
        ImGui::Render();

        glViewport(0, 0, width, height);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        if (eglSwapBuffers(display, surface) != EGL_TRUE)
        {
            LOGE("eglSwapBuffers 失败 %d", eglGetError());
            break;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }

    g_running = false;
    if (inputThread.joinable())
        inputThread.join();

    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();

    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (context != EGL_NO_CONTEXT)
        eglDestroyContext(display, context);
    if (surface != EGL_NO_SURFACE)
        eglDestroySurface(display, surface);
    eglTerminate(display);

    android::ANativeWindowCreator::Destroy(window);
    LOGI("已退出");
    return 0;
}
