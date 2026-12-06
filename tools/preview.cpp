// 桌面预览：把 ImGui 的绘制数据用软件光栅化出来，输出 PPM，供转 PNG。
// 只做预览用，不参与设备构建。

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <thread>
#include <chrono>
#include <vector>

#include "imgui.h"
#include "ui.h"

static int W = 720, H = 1600;
static std::vector<unsigned char> g_buf(W * H * 3);

static const unsigned char *g_atlas = nullptr;
static int g_aw = 0, g_ah = 0;

static inline void BlendPixel(int x, int y, float r, float g, float b, float a)
{
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0.0f)
        return;
    unsigned char *p = &g_buf[(y * W + x) * 3];
    float ia = 1.0f - a;
    p[0] = (unsigned char)(r * a + p[0] * ia);
    p[1] = (unsigned char)(g * a + p[1] * ia);
    p[2] = (unsigned char)(b * a + p[2] * ia);
}

static void Rasterize(const ImDrawData *dd)
{
    for (int li = 0; li < dd->CmdListsCount; ++li)
    {
        const ImDrawList *cl = dd->CmdLists[li];
        const ImDrawVert *vtx = cl->VtxBuffer.Data;
        const ImDrawIdx *idx = cl->IdxBuffer.Data;

        for (int ci = 0; ci < cl->CmdBuffer.Size; ++ci)
        {
            const ImDrawCmd &cmd = cl->CmdBuffer[ci];
            if (cmd.UserCallback)
                continue;

            float cx0 = cmd.ClipRect.x, cy0 = cmd.ClipRect.y;
            float cx1 = cmd.ClipRect.z, cy1 = cmd.ClipRect.w;
            bool useTex = (cmd.TextureId == (ImTextureID)(intptr_t)1) && g_atlas;

            for (unsigned int i = 0; i < cmd.ElemCount; i += 3)
            {
                const ImDrawVert &v0 = vtx[idx[i]];
                const ImDrawVert &v1 = vtx[idx[i + 1]];
                const ImDrawVert &v2 = vtx[idx[i + 2]];

                float minx = fminf(v0.pos.x, fminf(v1.pos.x, v2.pos.x));
                float maxx = fmaxf(v0.pos.x, fmaxf(v1.pos.x, v2.pos.x));
                float miny = fminf(v0.pos.y, fminf(v1.pos.y, v2.pos.y));
                float maxy = fmaxf(v0.pos.y, fmaxf(v1.pos.y, v2.pos.y));
                minx = fmaxf(minx, cx0); maxx = fminf(maxx, cx1);
                miny = fmaxf(miny, cy0); maxy = fminf(maxy, cy1);
                if (minx > maxx || miny > maxy)
                    continue;

                float d = (v1.pos.y - v2.pos.y) * (v0.pos.x - v2.pos.x) + (v2.pos.x - v1.pos.x) * (v0.pos.y - v2.pos.y);
                if (fabsf(d) < 1e-6f)
                    continue;

                int x0 = (int)floorf(minx), x1 = (int)ceilf(maxx);
                int y0 = (int)floorf(miny), y1 = (int)ceilf(maxy);
                for (int y = y0; y < y1; ++y)
                {
                    for (int x = x0; x < x1; ++x)
                    {
                        float px = x + 0.5f, py = y + 0.5f;
                        float w0 = ((v1.pos.y - v2.pos.y) * (px - v2.pos.x) + (v2.pos.x - v1.pos.x) * (py - v2.pos.y)) / d;
                        float w1 = ((v2.pos.y - v0.pos.y) * (px - v2.pos.x) + (v0.pos.x - v2.pos.x) * (py - v2.pos.y)) / d;
                        float w2 = 1.0f - w0 - w1;
                        if (w0 < -0.0001f || w1 < -0.0001f || w2 < -0.0001f)
                            continue;

                        float u = v0.uv.x * w0 + v1.uv.x * w1 + v2.uv.x * w2;
                        float v = v0.uv.y * w0 + v1.uv.y * w1 + v2.uv.y * w2;
                        float texA = 1.0f;
                        if (useTex)
                        {
                            int tx = (int)(u * g_aw), ty = (int)(v * g_ah);
                            if (tx < 0 || ty < 0 || tx >= g_aw || ty >= g_ah)
                                continue;
                            texA = g_atlas[ty * g_aw + tx] / 255.0f;
                        }
                        auto unpack = [](ImU32 c, float &r, float &g, float &b, float &a)
                        {
                            r = (c & 0xFF) / 255.0f;
                            g = ((c >> 8) & 0xFF) / 255.0f;
                            b = ((c >> 16) & 0xFF) / 255.0f;
                            a = ((c >> 24) & 0xFF) / 255.0f;
                        };
                        float r0, g0, b0, a0, r1, g1, b1, a1, r2, g2, b2, a2;
                        unpack(v0.col, r0, g0, b0, a0);
                        unpack(v1.col, r1, g1, b1, a1);
                        unpack(v2.col, r2, g2, b2, a2);
                        float rr = r0 * w0 + r1 * w1 + r2 * w2;
                        float gg = g0 * w0 + g1 * w1 + g2 * w2;
                        float bb = b0 * w0 + b1 * w1 + b2 * w2;
                        float aa = a0 * w0 + a1 * w1 + a2 * w2;
                        BlendPixel(x, y, rr * 255.f, gg * 255.f, bb * 255.f, aa * texA);
                    }
                }
            }
        }
    }
}

static void Background()
{
    for (int y = 0; y < H; ++y)
    {
        float t = (float)y / H;
        float r = 24 - 10 * t, g = 24 - 10 * t, b = 31 - 13 * t;
        for (int x = 0; x < W; ++x)
        {
            unsigned char *p = &g_buf[(y * W + x) * 3];
            p[0] = (unsigned char)r;
            p[1] = (unsigned char)g;
            p[2] = (unsigned char)b;
        }
    }
}

static void Save(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int y = 0; y < H; ++y)
        fwrite(&g_buf[y * W * 3], 1, W * 3, f);
    fclose(f);
}

int main(int argc, char **argv)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2((float)W, (float)H);
    io.DeltaTime = 1.0f / 60.0f;

    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    ImFont *font = io.Fonts->AddFontFromFileTTF("assets/font.ttf", 46.0f, &cfg, io.Fonts->GetGlyphRangesChineseFull());
    if (!font)
    {
        fprintf(stderr, "font load fail\n");
        return 1;
    }
    io.Fonts->Build();
    unsigned char *pixels = nullptr;
    io.Fonts->GetTexDataAsAlpha8(&pixels, &g_aw, &g_ah);
    g_atlas = pixels;
    io.Fonts->SetTexID((ImTextureID)(intptr_t)1);
    io.FontDefault = font;

    float s = 720.0f / 400.0f;
    ImVec2 panelPos(0, 0);
    bool closeReq = false;

    auto step = [&](int frames)
    {
        for (int i = 0; i < frames; ++i)
        {
            ImGui::NewFrame();
            ui::BuildOverlay(s, 0, &panelPos, &closeReq, ImVec2((float)W, (float)H));
            ImGui::Render();
            Background();
            Rasterize(ImGui::GetDrawData());
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
    };

    step(34);
    Save("preview_login.ppm");

    ui::DebugType("VIP-2026");
    step(8);
    Save("preview_typing.ppm");

    ui::DebugSubmit();
    step(3);
    Save("preview_error.ppm");

    ui::DebugClear();
    ui::DebugType("123456");
    step(6);
    ui::DebugSubmit();
    step(5);
    Save("preview_success.ppm");

    printf("done closeReq=%d\n", (int)closeReq);
    return 0;
}
