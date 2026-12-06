#include "shot.h"

#include <android/log.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <vector>
#include <thread>

#include "stb_image.h"

#define LOG_TAG "ImGuiCN"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

namespace
{
    std::mutex g_mutex;
    std::atomic<bool> g_busy{false};
    uint32_t g_color = 0;
    bool g_has = false;
    bool g_ready = false;

    const char *kShotPath = "/data/local/tmp/imgui_shot.png";
}

namespace shot
{
    void Request(float x0, float y0, float x1, float y1)
    {
        if (g_busy.exchange(true))
            return;

        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_ready = false;
            g_has = false;
        }

        const int rx0 = (int)x0, ry0 = (int)y0, rx1 = (int)x1, ry1 = (int)y1;

        std::thread([rx0, ry0, rx1, ry1]() {
            char cmd[256];
            snprintf(cmd, sizeof(cmd), "/system/bin/screencap -p %s", kShotPath);
            const int rc = system(cmd);

            uint32_t color = 0;
            bool ok = false;

            int w = 0, h = 0, n = 0;
            unsigned char *pixels = nullptr;
            std::vector<unsigned char> fileData;
            if (rc == 0)
            {
                FILE *fp = fopen(kShotPath, "rb");
                if (fp)
                {
                    fseek(fp, 0, SEEK_END);
                    const long size = ftell(fp);
                    fseek(fp, 0, SEEK_SET);
                    if (size > 0)
                    {
                        fileData.resize((size_t)size);
                        const size_t got = fread(fileData.data(), 1, (size_t)size, fp);
                        fileData.resize(got);
                    }
                    fclose(fp);
                }
                if (!fileData.empty())
                    pixels = stbi_load_from_memory(fileData.data(), (int)fileData.size(), &w, &h, &n, 4);
            }

            if (pixels && w > 0 && h > 0)
            {
                const int left = rx0 < 0 ? 0 : rx0;
                const int top = ry0 < 0 ? 0 : ry0;
                const int right = rx1 > w ? w : rx1;
                const int bottom = ry1 > h ? h : ry1;

                if (right - left >= 4 && bottom - top >= 4)
                {
                    long sr = 0, sg = 0, sb = 0, count = 0;
                    const int inset = 2;
                    for (int y = top; y < bottom; y += 1)
                    {
                        for (int x = left; x < right; x += 1)
                        {
                            // 只采样边缘一圈，避开文字本体
                            const bool edge = (x - left < inset) || (right - 1 - x < inset) ||
                                              (y - top < inset) || (bottom - 1 - y < inset);
                            if (!edge)
                                continue;
                            const unsigned char *p = pixels + ((size_t)y * w + x) * 4;
                            sr += p[0];
                            sg += p[1];
                            sb += p[2];
                            count++;
                        }
                    }
                    if (count > 0)
                    {
                        const int r = (int)(sr / count);
                        const int g = (int)(sg / count);
                        const int b = (int)(sb / count);
                        color = ((uint32_t)0xFF << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
                        ok = true;
                    }
                }
            }

            if (pixels)
                stbi_image_free(pixels);

            remove(kShotPath);
            LOGI("screencap rc=%d ok=%d color=%08x", rc, (int)ok, color);

            {
                std::lock_guard<std::mutex> lock(g_mutex);
                g_color = color;
                g_has = ok;
                g_ready = true;
            }
            g_busy = false;
        }).detach();
    }

    bool Poll(uint32_t &color)
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!g_ready)
            return false;
        g_ready = false;
        if (!g_has)
            return false;
        color = g_color;
        return true;
    }
}
