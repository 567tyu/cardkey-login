// 卡密登录 · Material 3 卡片 + 搜狗风格内置键盘
//   - 纯 ImDrawList 自绘（不用 ImGui 控件），触摸走 ImGui IO
//   - 键盘：候选栏 / 26 键 / 数字符号页 / 长按退格连删
//   - 校验通过后写入授权文件并自动关闭

#include "ui.h"

#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace ui
{
    std::atomic<bool> g_showComponents{true};
    void SetTouchPos(float, float, int) {}
    void SetScriptPath(const char *) {}

    namespace
    {
        // ---------------------------------------------------------------- 基础
        float g_s = 1.8f;
        float g_W = 720.0f, g_H = 1600.0f;
        ImFont *g_font = nullptr;
        ImDrawList *g_dl = nullptr;

        double Now()
        {
            using namespace std::chrono;
            static const auto t0 = steady_clock::now();
            return duration<double>(steady_clock::now() - t0).count();
        }

        float S(float v) { return v * g_s; }
        ImU32 C(int r, int g, int b, int a = 255) { return IM_COL32(r, g, b, a); }
        ImU32 Fade(ImU32 c, float f)
        {
            int a = (int)(((c >> 24) & 0xFF) * (f < 0 ? 0 : (f > 1 ? 1 : f)));
            return (c & 0x00FFFFFF) | ((ImU32)a << 24);
        }

        struct R
        {
            float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            R() = default;
            R(float a, float b, float c, float d) : x0(a), y0(b), x1(c), y1(d) {}
            bool In(ImVec2 p) const { return p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1; }
            float W() const { return x1 - x0; }
            float H() const { return y1 - y0; }
            ImVec2 Min() const { return ImVec2(x0, y0); }
            ImVec2 Max() const { return ImVec2(x1, y1); }
            ImVec2 Center() const { return ImVec2((x0 + x1) * 0.5f, (y0 + y1) * 0.5f); }
        };

        // MD3 深色令牌
        const ImU32 kScrim = C(0, 0, 0, 176);
        const ImU32 kSurface = C(29, 27, 32);
        const ImU32 kSurfaceHigh = C(43, 41, 48);
        const ImU32 kSurfaceHighest = C(54, 52, 59);
        const ImU32 kOutline = C(73, 69, 79);
        const ImU32 kOutlineSoft = C(147, 143, 153);
        const ImU32 kText = C(230, 224, 233);
        const ImU32 kTextDim = C(202, 196, 208);
        const ImU32 kMuted = C(147, 143, 153);
        const ImU32 kPrimary = C(208, 188, 255);
        const ImU32 kOnPrimary = C(56, 30, 114);
        const ImU32 kPrimaryContainer = C(79, 55, 139);
        const ImU32 kOnPrimaryContainer = C(234, 221, 255);
        const ImU32 kError = C(242, 184, 181);
        const ImU32 kGreen = C(109, 211, 162);
        const ImU32 kGreenDeep = C(46, 125, 88);

        // 键盘（搜狗深色皮肤）
        const ImU32 kKbBg = C(26, 25, 30);
        const ImU32 kKey = C(58, 56, 64);
        const ImU32 kKeyFn = C(43, 41, 48);
        const ImU32 kKeyHi = C(88, 85, 96);
        const ImU32 kBar = C(35, 33, 40);

        void Txt(const char *s, ImVec2 p, ImU32 col, float size)
        {
            g_dl->AddText(g_font, size, p, col, s);
        }
        ImVec2 TS(const char *s, float size)
        {
            return g_font->CalcTextSizeA(size, FLT_MAX, 0.0f, s);
        }
        void TxtIn(const char *s, R r, ImU32 col, float size)
        {
            ImVec2 t = TS(s, size);
            Txt(s, ImVec2(r.Center().x - t.x * 0.5f, r.Center().y - t.y * 0.5f), col, size);
        }
        void TxtSpaced(const std::string &s, ImVec2 p, ImU32 col, float size, float sp)
        {
            float x = p.x;
            char buf[2] = {0, 0};
            for (char c : s)
            {
                buf[0] = c;
                g_dl->AddText(g_font, size, ImVec2(x, p.y), col, buf);
                x += TS(buf, size).x + sp;
            }
        }
        float SpacedWidth(const std::string &s, float size, float sp)
        {
            float w = 0;
            char buf[2] = {0, 0};
            for (char c : s)
            {
                buf[0] = c;
                w += TS(buf, size).x + sp;
            }
            return w > 0 ? w - sp : 0;
        }

        // ---------------------------------------------------------------- 图标
        void IconClose(ImVec2 c, float r, ImU32 col, float th)
        {
            g_dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), col, th);
            g_dl->AddLine(ImVec2(c.x - r, c.y + r), ImVec2(c.x + r, c.y - r), col, th);
        }

        void IconLock(ImVec2 c, float r, ImU32 col, float th)
        {
            float bw = r * 0.92f, bh = r * 0.74f;
            R body(c.x - bw * 0.5f, c.y - bh * 0.5f + r * 0.16f, c.x + bw * 0.5f, c.y + bh * 0.5f + r * 0.16f);
            // 锁梁
            g_dl->PathArcTo(ImVec2(c.x, body.y0 + r * 0.02f), r * 0.33f, 3.14159265f, 6.2831853f, 20);
            g_dl->PathStroke(col, 0, th);
            // 锁体
            g_dl->AddRectFilled(body.Min(), body.Max(), col, r * 0.20f);
            // 锁孔
            g_dl->AddCircleFilled(ImVec2(c.x, body.Center().y - r * 0.04f), r * 0.11f, kPrimaryContainer);
            g_dl->AddRectFilled(ImVec2(c.x - r * 0.045f, body.Center().y + r * 0.02f),
                                ImVec2(c.x + r * 0.045f, body.Center().y + r * 0.20f), kPrimaryContainer, r * 0.03f);
        }

        void IconBackspace(ImVec2 c, float r, ImU32 col, float th)
        {
            float w = r * 0.8f, h = r * 0.62f;
            ImVec2 a(c.x - w, c.y), b(c.x - w * 0.42f, c.y - h), d(c.x + w, c.y - h),
                e(c.x + w, c.y + h), f(c.x - w * 0.42f, c.y + h);
            ImVec2 pts[6] = {a, b, d, e, f, a};
            g_dl->AddPolyline(pts, 6, col, 0, th);
            float k = r * 0.26f;
            g_dl->AddLine(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), col, th);
            g_dl->AddLine(ImVec2(c.x - k, c.y + k), ImVec2(c.x + k, c.y - k), col, th);
        }

        void IconShift(ImVec2 c, float r, ImU32 col, float th, bool solid)
        {
            float w = r * 0.72f, h = r * 0.92f;
            ImVec2 top(c.x, c.y - h * 0.62f);
            ImVec2 l(c.x - w, c.y - h * 0.02f), rr(c.x + w, c.y - h * 0.02f);
            ImVec2 bl(c.x - w * 0.46f, c.y - h * 0.02f), br(c.x + w * 0.46f, c.y - h * 0.02f);
            ImVec2 bl2(c.x - w * 0.46f, c.y + h * 0.62f), br2(c.x + w * 0.46f, c.y + h * 0.62f);
            if (solid)
            {
                g_dl->AddTriangleFilled(top, l, rr, col);
                g_dl->AddRectFilled(bl, br2, col);
            }
            else
            {
                ImVec2 pts[6] = {bl2, bl, top, rr, br, br2};
                g_dl->AddPolyline(pts, 6, col, 0, th);
            }
        }

        void IconCheck(ImVec2 c, float r, ImU32 col, float th)
        {
            g_dl->AddLine(ImVec2(c.x - r * 0.62f, c.y + r * 0.02f), ImVec2(c.x - r * 0.18f, c.y + r * 0.46f), col, th);
            g_dl->AddLine(ImVec2(c.x - r * 0.18f, c.y + r * 0.46f), ImVec2(c.x + r * 0.66f, c.y - r * 0.46f), col, th);
        }

        void IconChevronDown(ImVec2 c, float r, ImU32 col, float th)
        {
            g_dl->AddLine(ImVec2(c.x - r, c.y - r * 0.4f), ImVec2(c.x, c.y + r * 0.45f), col, th);
            g_dl->AddLine(ImVec2(c.x, c.y + r * 0.45f), ImVec2(c.x + r, c.y - r * 0.4f), col, th);
        }

        // ---------------------------------------------------------------- 状态
        enum
        {
            A_CHAR = 1,
            A_BACK,
            A_SHIFT,
            A_PAGE0,
            A_PAGE1,
            A_SPACE,
            A_SUBMIT,
        };

        struct Key
        {
            R r;
            int act = A_CHAR;
            char ch = 0;
            const char *label = "";
            bool fn = false;       // 功能键配色
            bool primary = false;  // 主色键
            bool icon = false;
        };

        std::string g_key;
        bool g_kb = true;          // 键盘显示
        int g_page = 0;            // 0 字母 / 1 数字符号
        bool g_shift = false, g_caps = false;
        double g_shiftTap = -10;
        double g_errAt = -10;
        double g_okAt = -1;
        double g_enterAt = 0;
        bool g_boot = false;
        bool g_done = false;
        float g_cardFixedY = -1;
        bool g_licenseWritten = false;

        std::vector<std::string> g_history;
        bool g_histLoaded = false;

        // 布局
        R g_card, g_field, g_btn, g_close, g_kbBox, g_bar, g_hide, g_showKbBtn;
        std::vector<Key> g_keys;
        std::vector<R> g_candRects;
        std::vector<std::string> g_cands;

        // 输入
        int g_pressKey = -1;
        bool g_pressField = false, g_pressBtn = false, g_pressClose = false,
             g_pressHide = false, g_pressShowKb = false;
        int g_pressCand = -1;
        bool g_prevDown = false;
        double g_pressAt = 0, g_repeatAt = 0;

        struct Ripple
        {
            ImVec2 c;
            double t;
        };
        std::vector<Ripple> g_ripples;

        // ---------------------------------------------------------------- 文件
        std::vector<std::string> ReadLines(const char *path, int maxLines)
        {
            std::vector<std::string> out;
            FILE *f = fopen(path, "r");
            if (!f)
                return out;
            char buf[256];
            while (fgets(buf, sizeof(buf), f) && (int)out.size() < maxLines)
            {
                std::string s(buf);
                while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' '))
                    s.pop_back();
                if (!s.empty())
                    out.push_back(s);
            }
            fclose(f);
            return out;
        }

        void AppendHistory(const std::string &k)
        {
            std::vector<std::string> lines = ReadLines("/data/local/tmp/cardkey_history", 20);
            std::vector<std::string> out;
            out.push_back(k);
            for (auto &s : lines)
                if (s != k && out.size() < 5)
                    out.push_back(s);
            FILE *f = fopen("/data/local/tmp/cardkey_history", "w");
            if (!f)
                return;
            for (auto &s : out)
                fprintf(f, "%s\n", s.c_str());
            fclose(f);
        }

        bool KeyAccepted(const std::string &k)
        {
            auto file = ReadLines("/data/local/tmp/cardkey.txt", 1);
            std::string expect = file.empty() ? std::string("123456") : file[0];
            return k == expect;
        }

        // ---------------------------------------------------------------- 文本编辑
        void Insert(char c)
        {
            if (g_key.size() >= 32)
                return;
            if (c >= 'a' && c <= 'z' && (g_shift || g_caps))
                c = (char)(c - 'a' + 'A');
            g_key.push_back(c);
            g_errAt = -10;
            if (g_shift && !g_caps)
                g_shift = false;
        }

        void Backspace()
        {
            if (!g_key.empty())
                g_key.pop_back();
            g_errAt = -10;
        }

        void Submit()
        {
            if (g_key.empty())
                return;
            if (KeyAccepted(g_key))
            {
                if (g_okAt < 0)
                {
                    g_okAt = Now();
                    g_cardFixedY = g_card.y0;
                }
            }
            else
            {
                g_errAt = Now();
            }
        }

        // ---------------------------------------------------------------- 布局
        void BuildLayout()
        {
            g_keys.clear();
            g_candRects.clear();
            g_cands.clear();

            const float margin = S(20);
            float cardH = S(356);
            float cardY;
            if (g_cardFixedY >= 0)
            {
                cardY = g_cardFixedY;
            }
            else
            {
                float areaBot = g_kb ? (g_H - S(252)) : g_H;
                cardY = (areaBot - cardH) * 0.45f;
                if (cardY < S(50))
                    cardY = S(50);
                cardY += (1.0f - std::min(1.0f, (float)((Now() - g_enterAt) / 0.34))) * S(22);
            }
            g_card = R(margin, cardY, g_W - margin, cardY + cardH);
            g_close = R(g_card.x1 - S(56), g_card.y0 + S(8), g_card.x1 - S(12), g_card.y0 + S(52));

            float ix0 = g_card.x0 + S(24), ix1 = g_card.x1 - S(24);
            g_field = R(ix0, g_card.y0 + S(154), ix1, g_card.y0 + S(210));
            g_btn = R(ix0, g_card.y0 + S(250), ix1, g_card.y0 + S(302));

            // 键盘
            if (g_kb)
            {
                g_kbBox = R(0, g_H - S(252), g_W, g_H);
                g_bar = R(0, g_kbBox.y0, g_W, g_kbBox.y0 + S(40));
                g_hide = R(g_W - S(52), g_bar.y0 + S(2), g_W - S(12), g_bar.y1 - S(2));

                float side = S(6), gap = S(6), rowH = S(44);
                float top = g_bar.y1 + S(8);
                float kw = (g_W - side * 2 - gap * 9) / 10.0f;

                auto rowY = [&](int i) { return top + i * (rowH + gap); };

                if (g_page == 0)
                {
                    const char *r0 = "qwertyuiop";
                    for (int i = 0; i < 10; i++)
                    {
                        float x = side + i * (kw + gap);
                        Key k;
                        k.r = R(x, rowY(0), x + kw, rowY(0) + rowH);
                        k.ch = r0[i];
                        k.label = nullptr;
                        g_keys.push_back(k);
                    }
                    float off = (kw + gap) * 0.5f;
                    const char *r1 = "asdfghjkl";
                    for (int i = 0; i < 9; i++)
                    {
                        float x = side + off + i * (kw + gap);
                        Key k;
                        k.r = R(x, rowY(1), x + kw, rowY(1) + rowH);
                        k.ch = r1[i];
                        g_keys.push_back(k);
                    }
                    float fnW = (g_W - side * 2 - 7 * kw - 8 * gap) * 0.5f;
                    {
                        Key k;
                        k.r = R(side, rowY(2), side + fnW, rowY(2) + rowH);
                        k.act = A_SHIFT;
                        k.fn = true;
                        k.icon = true;
                        g_keys.push_back(k);
                    }
                    const char *r2 = "zxcvbnm";
                    for (int i = 0; i < 7; i++)
                    {
                        float x = side + fnW + gap + i * (kw + gap);
                        Key k;
                        k.r = R(x, rowY(2), x + kw, rowY(2) + rowH);
                        k.ch = r2[i];
                        g_keys.push_back(k);
                    }
                    {
                        float x = side + fnW + gap + 7 * (kw + gap);
                        Key k;
                        k.r = R(x, rowY(2), x + fnW, rowY(2) + rowH);
                        k.act = A_BACK;
                        k.fn = true;
                        k.icon = true;
                        g_keys.push_back(k);
                    }
                    // 底行
                    float b0 = S(56), b2 = S(76);
                    float sp = g_W - side * 2 - b0 * 2 - b2 - gap * 3;
                    {
                        Key k;
                        k.r = R(side, rowY(3), side + b0, rowY(3) + rowH);
                        k.act = A_PAGE1;
                        k.label = "符";
                        k.fn = true;
                        g_keys.push_back(k);
                    }
                    {
                        Key k;
                        k.r = R(side + b0 + gap, rowY(3), side + b0 * 2 + gap, rowY(3) + rowH);
                        k.act = A_PAGE1;
                        k.label = "123";
                        k.fn = true;
                        g_keys.push_back(k);
                    }
                    {
                        float x = side + b0 * 2 + gap * 2;
                        Key k;
                        k.r = R(x, rowY(3), x + sp, rowY(3) + rowH);
                        k.act = A_SPACE;
                        k.label = "空格";
                        k.fn = true;
                        g_keys.push_back(k);
                    }
                    {
                        float x = side + b0 * 2 + gap * 3 + sp;
                        Key k;
                        k.r = R(x, rowY(3), x + b2, rowY(3) + rowH);
                        k.act = A_SUBMIT;
                        k.label = "验证";
                        k.primary = true;
                        g_keys.push_back(k);
                    }
                }
                else
                {
                    const char *r0 = "1234567890";
                    for (int i = 0; i < 10; i++)
                    {
                        float x = side + i * (kw + gap);
                        Key k;
                        k.r = R(x, rowY(0), x + kw, rowY(0) + rowH);
                        k.ch = r0[i];
                        g_keys.push_back(k);
                    }
                    const char *r1 = "@#$%&*-+()";
                    for (int i = 0; i < 10; i++)
                    {
                        float x = side + i * (kw + gap);
                        Key k;
                        k.r = R(x, rowY(1), x + kw, rowY(1) + rowH);
                        k.ch = r1[i];
                        g_keys.push_back(k);
                    }
                    float fnW = (g_W - side * 2 - 7 * kw - 8 * gap) * 0.5f;
                    {
                        Key k;
                        k.r = R(side, rowY(2), side + fnW, rowY(2) + rowH);
                        k.act = A_PAGE0;
                        k.label = "ABC";
                        k.fn = true;
                        g_keys.push_back(k);
                    }
                    const char *r2 = ".,:;!?/";
                    for (int i = 0; i < 7; i++)
                    {
                        float x = side + fnW + gap + i * (kw + gap);
                        Key k;
                        k.r = R(x, rowY(2), x + kw, rowY(2) + rowH);
                        k.ch = r2[i];
                        g_keys.push_back(k);
                    }
                    {
                        float x = side + fnW + gap + 7 * (kw + gap);
                        Key k;
                        k.r = R(x, rowY(2), x + fnW, rowY(2) + rowH);
                        k.act = A_BACK;
                        k.fn = true;
                        k.icon = true;
                        g_keys.push_back(k);
                    }
                    float b0 = S(56), b2 = S(76);
                    float sp = g_W - side * 2 - b0 - b2 - gap * 2;
                    {
                        Key k;
                        k.r = R(side, rowY(3), side + b0, rowY(3) + rowH);
                        k.act = A_PAGE0;
                        k.label = "ABC";
                        k.fn = true;
                        g_keys.push_back(k);
                    }
                    {
                        float x = side + b0 + gap;
                        Key k;
                        k.r = R(x, rowY(3), x + sp, rowY(3) + rowH);
                        k.act = A_SPACE;
                        k.label = "空格";
                        k.fn = true;
                        g_keys.push_back(k);
                    }
                    {
                        float x = side + b0 + gap * 2 + sp;
                        Key k;
                        k.r = R(x, rowY(3), x + b2, rowY(3) + rowH);
                        k.act = A_SUBMIT;
                        k.label = "验证";
                        k.primary = true;
                        g_keys.push_back(k);
                    }
                }
                // 收起键盘按钮
                g_showKbBtn = R(0, 0, 0, 0);
            }
            else
            {
                g_kbBox = R(0, g_H, g_W, g_H);
                g_bar = R(0, 0, 0, 0);
                g_hide = R(0, 0, 0, 0);
                g_showKbBtn = R(g_W * 0.5f - S(58), g_H - S(64), g_W * 0.5f + S(58), g_H - S(20));
            }

            // 候选（最近使用）
            if (g_histLoaded && g_kb)
            {
                float x = S(14);
                float cap = g_hide.x0 - S(8);
                for (auto &h : g_history)
                {
                    if (g_cands.size() >= 3)
                        break;
                    ImVec2 t = TS(h.c_str(), S(14));
                    float w = t.x + S(18);
                    if (x + w > cap)
                        break;
                    g_cands.push_back(h);
                    g_candRects.push_back(R(x, g_bar.y0 + S(6), x + w, g_bar.y1 - S(6)));
                    x += w + S(2);
                }
            }
        }

        int HitKey(ImVec2 p)
        {
            for (int i = 0; i < (int)g_keys.size(); i++)
                if (g_keys[i].r.In(p))
                    return i;
            return -1;
        }

        int HitCand(ImVec2 p)
        {
            for (int i = 0; i < (int)g_candRects.size(); i++)
                if (g_candRects[i].In(p))
                    return i;
            return -1;
        }

        void AddRipple(ImVec2 c) { g_ripples.push_back({c, Now()}); }

        // ---------------------------------------------------------------- 输入
        void HandleInput()
        {
            ImGuiIO &io = ImGui::GetIO();
            ImVec2 mp = io.MousePos;
            bool down = ImGui::IsMouseDown(0);
            double now = Now();

            if (g_okAt >= 0)
            {
                g_prevDown = down;
                return; // 成功页不再响应
            }

            if (down && !g_prevDown)
            {
                g_pressKey = HitKey(mp);
                g_pressCand = HitCand(mp);
                g_pressField = g_field.In(mp);
                g_pressBtn = g_btn.In(mp);
                g_pressClose = g_close.In(mp);
                g_pressHide = g_hide.In(mp);
                g_pressShowKb = g_showKbBtn.W() > 0 && g_showKbBtn.In(mp);
                g_pressAt = now;
                g_repeatAt = now + 0.40;
                if (g_pressBtn)
                    AddRipple(mp);
            }

            if (down && g_pressKey >= 0 && g_pressKey < (int)g_keys.size() &&
                g_keys[g_pressKey].act == A_BACK)
            {
                if (now > g_repeatAt)
                {
                    Backspace();
                    g_repeatAt = now + 0.055;
                }
            }

            if (!down && g_prevDown)
            {
                int idx = HitKey(mp);
                if (g_pressKey >= 0 && idx == g_pressKey && idx < (int)g_keys.size())
                {
                    const Key &k = g_keys[idx];
                    switch (k.act)
                    {
                    case A_CHAR:
                        Insert(k.ch);
                        break;
                    case A_BACK:
                        Backspace();
                        break;
                    case A_SHIFT:
                    {
                        if (now - g_shiftTap < 0.32)
                        {
                            g_caps = !g_caps;
                            g_shift = false;
                        }
                        else
                        {
                            g_shift = !g_shift;
                        }
                        g_shiftTap = now;
                        break;
                    }
                    case A_PAGE0:
                        g_page = 0;
                        break;
                    case A_PAGE1:
                        g_page = 1;
                        break;
                    case A_SPACE:
                        Insert(' ');
                        break;
                    case A_SUBMIT:
                        Submit();
                        break;
                    }
                }
                else if (g_pressCand >= 0 && HitCand(mp) == g_pressCand)
                {
                    g_key = g_cands[g_pressCand];
                    g_errAt = -10;
                }
                else if (g_pressBtn && g_btn.In(mp))
                {
                    Submit();
                }
                else if (g_pressField && g_field.In(mp))
                {
                    g_kb = true;
                }
                else if (g_pressShowKb && g_showKbBtn.In(mp))
                {
                    g_kb = true;
                }
                else if (g_pressHide && g_hide.In(mp))
                {
                    g_kb = false;
                }
                else if (g_pressClose && g_close.In(mp))
                {
                    g_done = true;
                }

                g_pressKey = -1;
                g_pressCand = -1;
                g_pressField = g_pressBtn = g_pressClose = g_pressHide = g_pressShowKb = false;
            }

            g_prevDown = down;
        }

        // ---------------------------------------------------------------- 绘制
        void DrawKeyboard(float alpha)
        {
            if (!g_kb || alpha <= 0.01f)
                return;

            g_dl->AddRectFilled(ImVec2(g_kbBox.x0, g_kbBox.y0 + S(6)), ImVec2(g_kbBox.x1, g_kbBox.y1), Fade(kKbBg, alpha), S(18), ImDrawFlags_RoundCornersTop);
            g_dl->AddRectFilled(g_kbBox.Min(), g_kbBox.Max(), Fade(kKbBg, alpha), S(18), ImDrawFlags_RoundCornersTop);
            g_dl->AddRectFilled(ImVec2(0, g_hide.y0), ImVec2(g_W, g_bar.y1), Fade(kBar, alpha), S(18), ImDrawFlags_RoundCornersTop);

            // 候选栏
            if (g_cands.empty())
            {
                const char *hint = "输入卡密后可在此选择最近使用";
                ImVec2 t = TS(hint, S(12.5f));
                Txt(hint, ImVec2(S(14), g_bar.Center().y - t.y * 0.5f), Fade(kMuted, alpha), S(12.5f));
            }
            else
            {
                for (int i = 0; i < (int)g_cands.size(); i++)
                {
                    R r = g_candRects[i];
                    const char *s = g_cands[i].c_str();
                    ImVec2 t = TS(s, S(14));
                    Txt(s, ImVec2(r.x0 + S(9), r.Center().y - t.y * 0.5f), Fade(i == 0 ? kPrimary : kTextDim, alpha), S(14));
                    if (i)
                        g_dl->AddLine(ImVec2(r.x0 - S(1), r.y0 + S(2)), ImVec2(r.x0 - S(1), r.y1 - S(2)), Fade(C(255, 255, 255, 28), alpha), 1);
                }
            }
            IconChevronDown(g_hide.Center(), S(7), Fade(kTextDim, alpha), S(2.0f));

            // 按键
            for (int i = 0; i < (int)g_keys.size(); i++)
            {
                const Key &k = g_keys[i];
                bool pressed = (i == g_pressKey) && ImGui::IsMouseDown(0);
                ImU32 bg = k.primary ? kPrimary : (k.fn ? kKeyFn : kKey);
                ImU32 fg = k.primary ? kOnPrimary : kText;
                if (k.act == A_SHIFT && (g_shift || g_caps))
                {
                    bg = kPrimaryContainer;
                    fg = kOnPrimaryContainer;
                }
                if (pressed)
                    bg = k.primary ? C(185, 165, 235) : (k.fn ? C(56, 54, 64) : kKeyHi);

                float rad = S(8);
                g_dl->AddRectFilled(ImVec2(k.r.x0, k.r.y0 + S(1.2f)), ImVec2(k.r.x1, k.r.y1 + S(1.2f)), C(0, 0, 0, 90), rad);
                g_dl->AddRectFilled(k.r.Min(), k.r.Max(), Fade(bg, alpha), rad);
                if (!k.primary && !pressed)
                    g_dl->AddRectFilled(ImVec2(k.r.x0, k.r.y0), ImVec2(k.r.x1, k.r.y0 + S(1)), Fade(C(255, 255, 255, 10), alpha), rad);

                if (k.icon)
                {
                    if (k.act == A_BACK)
                        IconBackspace(k.r.Center(), S(11), Fade(fg, alpha), S(1.9f));
                    else
                        IconShift(k.r.Center(), S(11), Fade(fg, alpha), S(1.9f), g_caps);
                }
                else if (k.act == A_CHAR)
                {
                    char buf[2] = {k.ch, 0};
                    if (g_shift || g_caps)
                        buf[0] = (char)(buf[0] - 'a' + 'A');
                    ImVec2 t = TS(buf, S(19));
                    Txt(buf, ImVec2(k.r.Center().x - t.x * 0.5f, k.r.Center().y - t.y * 0.5f), Fade(fg, alpha), S(19));
                }
                else
                {
                    float fs = (k.act == A_SUBMIT) ? S(15) : S(14);
                    ImVec2 t = TS(k.label, fs);
                    Txt(k.label, ImVec2(k.r.Center().x - t.x * 0.5f, k.r.Center().y - t.y * 0.5f), Fade(fg, alpha), fs);
                }
            }
        }

        void DrawLogin(float appear)
        {
            R card = g_card;
            // 阴影
            for (int i = 8; i >= 1; i--)
            {
                float e = S(1.4f) * i;
                g_dl->AddRectFilled(ImVec2(card.x0 - e, card.y0 - e + S(2)), ImVec2(card.x1 + e, card.y1 + e + S(2)),
                                    C(0, 0, 0, 5), S(28) + e);
            }
            g_dl->AddRectFilled(card.Min(), card.Max(), kSurface, S(28));
            g_dl->AddRect(card.Min(), card.Max(), C(255, 255, 255, 11), S(28), 0, 1);

            // 图标
            ImVec2 ic(card.x0 + S(46), card.y0 + S(44));
            g_dl->AddCircleFilled(ic, S(22), kPrimaryContainer);
            IconLock(ic, S(11), kOnPrimaryContainer, S(1.9f));

            // 关闭
            IconClose(g_close.Center(), S(8.5f), kOutlineSoft, S(1.8f));

            Txt("卡密登录", ImVec2(card.x0 + S(24), card.y0 + S(80)), kText, S(25));
            Txt("输入授权卡密以继续使用", ImVec2(card.x0 + S(24), card.y0 + S(118)), kMuted, S(13));

            // 输入框
            bool focused = g_kb;
            float errAge = (float)(Now() - g_errAt);
            bool err = errAge < 2.4f;
            float shake = 0;
            if (err && errAge < 0.42f)
                shake = std::sin(errAge * 52.0f) * S(5) * (1.0f - errAge / 0.42f);

            R f = g_field;
            f.x0 += shake;
            f.x1 += shake;
            g_dl->AddRectFilled(f.Min(), f.Max(), C(24, 22, 28), S(4));
            ImU32 border = err ? kError : (focused ? kPrimary : kOutline);
            g_dl->AddRect(f.Min(), f.Max(), border, S(4), 0, focused || err ? S(2) : S(1.4f));

            // 浮动标签
            {
                float lw = TS("卡密", S(12)).x;
                R hole(f.x0 + S(16), f.y0 - S(8), f.x0 + S(16) + lw + S(8), f.y0 + S(8));
                g_dl->AddRectFilled(hole.Min(), hole.Max(), kSurface);
                ImU32 lc = err ? kError : (focused ? kPrimary : kMuted);
                Txt("卡密", ImVec2(f.x0 + S(16) + S(4), f.y0 - S(8)), lc, S(12));
            }

            // 文本
            {
                float fs = S(18), sp = S(1.6f);
                float x = f.x0 + S(16);
                float maxW = f.W() - S(48);
                float tw = SpacedWidth(g_key, fs, sp);
                if (tw > maxW)
                    x -= (tw - maxW);
                TxtSpaced(g_key, ImVec2(x, f.Center().y - fs * 0.62f), kText, fs, sp);

                if (focused)
                {
                    float blink = 0.5f + 0.5f * std::cos((float)(Now() * 12.5663706144 / 1.06));
                    if (blink > 0.05f)
                    {
                        float cx = x + tw + S(1.5f);
                        if (g_key.empty())
                            cx = f.x0 + S(16);
                        g_dl->AddRectFilled(ImVec2(cx, f.Center().y - S(11)), ImVec2(cx + S(2), f.Center().y + S(11)), Fade(kPrimary, blink), S(1));
                    }
                }
                if (!g_key.empty())
                {
                    ImVec2 cc(f.x1 - S(24), f.Center().y);
                    g_dl->AddCircleFilled(cc, S(11), C(60, 58, 66));
                    IconClose(cc, S(4.5f), kTextDim, S(1.5f));
                }
            }

            // 辅助行
            {
                if (err)
                    Txt("卡密错误，请重新输入", ImVec2(f.x0 + S(4), f.y1 + S(8)), kError, S(12));
                else
                    Txt("4–32 位字母、数字或符号", ImVec2(f.x0 + S(4), f.y1 + S(8)), kMuted, S(12));

                char cnt[32];
                snprintf(cnt, sizeof(cnt), "%d/32", (int)g_key.size());
                ImVec2 t = TS(cnt, S(12));
                Txt(cnt, ImVec2(f.x1 - S(4) - t.x, f.y1 + S(8)), kMuted, S(12));
            }

            // 主按钮
            {
                bool on = !g_key.empty();
                ImU32 bg = on ? kPrimary : C(70, 66, 78);
                if (on && g_pressBtn && g_btn.In(ImGui::GetIO().MousePos))
                    bg = C(186, 165, 238);
                g_dl->AddRectFilled(g_btn.Min(), g_btn.Max(), bg, S(26));
                ImU32 fg = on ? kOnPrimary : C(120, 115, 128);
                TxtIn("验证并进入", g_btn, fg, S(16));
            }

            // 页脚
            TxtIn("卡密由发行方提供，请勿泄露给他人", R(g_card.x0, g_card.y0 + S(318), g_card.x1, g_card.y0 + S(340)), C(147, 143, 153, 160), S(11.5f));
        }

        void DrawSuccess()
        {
            R card = g_card;
            for (int i = 8; i >= 1; i--)
            {
                float e = S(1.4f) * i;
                g_dl->AddRectFilled(ImVec2(card.x0 - e, card.y0 - e + S(2)), ImVec2(card.x1 + e, card.y1 + e + S(2)),
                                    C(0, 0, 0, 5), S(28) + e);
            }
            g_dl->AddRectFilled(card.Min(), card.Max(), kSurface, S(28));
            g_dl->AddRect(card.Min(), card.Max(), C(255, 255, 255, 11), S(28), 0, 1);

            float t = (float)(Now() - g_okAt);
            float pop = std::min(1.0f, t / 0.28f);
            float ease = 1.0f - (1.0f - pop) * (1.0f - pop);
            ImVec2 cc(card.Center().x, card.y0 + S(108));

            float ring = std::fmod(t, 1.6f) / 1.6f;
            g_dl->AddCircle(cc, S(34) + ring * S(26), Fade(kGreen, 0.28f * (1 - ring)), 48, S(2));

            g_dl->AddCircleFilled(cc, S(34) * (0.7f + 0.3f * ease), kGreenDeep);
            IconCheck(cc, S(16) * ease, kGreen, S(4.2f));

            TxtIn("验证成功", R(card.x0, card.y0 + S(160), card.x1, card.y0 + S(196)), kText, S(22));
            TxtIn("授权已激活，正在进入…", R(card.x0, card.y0 + S(198), card.x1, card.y0 + S(226)), kMuted, S(13));

            TxtIn("窗口将在 2 秒后自动关闭", R(card.x0, card.y0 + S(296), card.x1, card.y0 + S(318)), C(147, 143, 153, 150), S(11.5f));

            // 线性进度
            R bar(card.Center().x - S(90), card.y0 + S(252), card.Center().x + S(90), card.y0 + S(255));
            g_dl->AddRectFilled(bar.Min(), bar.Max(), C(255, 255, 255, 26), S(2));
            float p = std::min(1.0f, t / 1.7f);
            g_dl->AddRectFilled(bar.Min(), ImVec2(bar.x0 + bar.W() * p, bar.y1), kPrimary, S(2));
        }
    } // namespace

    void DebugType(const char *utf8)
    {
        if (!utf8)
            return;
        for (const char *p = utf8; *p; ++p)
            Insert(*p);
        g_kb = true;
    }

    void DebugClear()
    {
        g_key.clear();
        g_errAt = -10;
    }

    void DebugSubmit() { Submit(); }

    void DebugSetKeyboard(bool show) { g_kb = show; }

    void BuildOverlay(float s, ImTextureID demoTexture, ImVec2 *panelPos,
                      bool *closeRequested, ImVec2 displaySize)
    {
        (void)demoTexture;
        (void)panelPos;

        g_s = s;
        g_W = displaySize.x;
        g_H = displaySize.y;
        g_font = ImGui::GetIO().FontDefault;
        if (!g_font)
            g_font = ImGui::GetFont();
        g_dl = ImGui::GetForegroundDrawList();

        if (!g_boot)
        {
            g_boot = true;
            g_enterAt = Now();
            g_history = ReadLines("/data/local/tmp/cardkey_history", 5);
            g_histLoaded = true;
        }

        BuildLayout();
        HandleInput();
        BuildLayout();

        if (g_okAt >= 0 && !g_licenseWritten && Now() - g_okAt > 0.05)
        {
            g_licenseWritten = true;
            FILE *f = fopen("/data/local/tmp/cardkey_license", "w");
            if (f)
            {
                fprintf(f, "%s\n", g_key.c_str());
                fclose(f);
            }
            AppendHistory(g_key);
        }
        if (g_okAt >= 0 && Now() - g_okAt > 1.85)
            g_done = true;

        float appear = std::min(1.0f, (float)((Now() - g_enterAt) / 0.28));
        float kbAlpha = g_okAt >= 0 ? std::max(0.0f, 1.0f - (float)((Now() - g_okAt) / 0.22)) : 1.0f;

        // 遮罩
        g_dl->AddRectFilled(ImVec2(0, 0), ImVec2(g_W, g_H), Fade(kScrim, appear));

        // 涟漪
        for (int i = (int)g_ripples.size() - 1; i >= 0; i--)
        {
            float age = (float)(Now() - g_ripples[i].t);
            if (age > 0.5f)
            {
                g_ripples.erase(g_ripples.begin() + i);
                continue;
            }
            float p = age / 0.5f;
            g_dl->AddCircleFilled(g_ripples[i].c, S(12) + p * S(90), Fade(kOnPrimary, 0.16f * (1 - p)), 40);
        }

        float cardAlpha = appear;
        g_dl->PushClipRect(ImVec2(0, 0), ImVec2(g_W, g_H), true);
        if (g_okAt >= 0)
        {
            DrawSuccess();
        }
        else
        {
            DrawLogin(cardAlpha);
        }
        DrawKeyboard(kbAlpha);
        if (!g_kb && g_okAt < 0)
        {
            // 唤起键盘的小胶囊
            g_dl->AddRectFilled(g_showKbBtn.Min(), g_showKbBtn.Max(), Fade(kSurfaceHigh, 0.96f), S(20));
            TxtIn("键盘", g_showKbBtn, kTextDim, S(14));
        }
        g_dl->PopClipRect();

        if (g_done && closeRequested)
            *closeRequested = true;
    }
} // namespace ui
