#include "touch.h"

#include <android/log.h>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <vector>

#define LOG_TAG "ImGuiCN"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace
{
    bool TestBit(const unsigned char *buf, int bit)
    {
        return (buf[bit >> 3] & (1 << (bit & 7))) != 0;
    }
}

bool TouchReader::Init()
{
    DIR *dir = opendir("/dev/input");
    if (!dir)
    {
        LOGE("无法打开 /dev/input（需要 root）");
        return false;
    }

    int bestScore = 0;
    struct dirent *entry = nullptr;
    while ((entry = readdir(dir)) != nullptr)
    {
        if (strncmp(entry->d_name, "event", 5) != 0)
            continue;

        char path[160];
        snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0)
            continue;

        unsigned char absBits[ABS_MAX / 8 + 2] = {0};
        unsigned char keyBits[KEY_MAX / 8 + 2] = {0};
        ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(absBits)), absBits);
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits);

        const bool hasMt = TestBit(absBits, ABS_MT_POSITION_X) && TestBit(absBits, ABS_MT_POSITION_Y);
        const bool hasLegacy = TestBit(absBits, ABS_X) && TestBit(absBits, ABS_Y);
        const bool hasBtn = TestBit(keyBits, BTN_TOUCH) || TestBit(keyBits, BTN_TOOL_FINGER);

        int score = (hasMt ? 100 : 0) + (hasBtn ? 50 : 0) + (hasLegacy ? 20 : 0);
        if (score <= bestScore)
        {
            close(fd);
            continue;
        }

        if (m_fd >= 0)
            close(m_fd);
        m_fd = fd;
        bestScore = score;
        m_hasMt = hasMt;
        snprintf(m_path, sizeof(m_path), "%s", path);

        int code = hasMt ? ABS_MT_POSITION_X : ABS_X;
        struct input_absinfo info{};
        if (ioctl(fd, EVIOCGABS(code), &info) == 0)
        {
            m_xMin = info.minimum;
            m_xMax = info.maximum;
        }
        code = hasMt ? ABS_MT_POSITION_Y : ABS_Y;
        if (ioctl(fd, EVIOCGABS(code), &info) == 0)
        {
            m_yMin = info.minimum;
            m_yMax = info.maximum;
        }
    }
    closedir(dir);

    if (m_fd < 0)
    {
        LOGE("没有找到触摸设备（需要 root，且 /dev/input 可读）");
        fprintf(stderr, "[!] 没有找到触摸设备\n");
        return false;
    }

    LOGI("触摸设备: %s  范围 x[%d,%d] y[%d,%d] MT=%d", m_path, m_xMin, m_xMax, m_yMin, m_yMax, (int)m_hasMt);
    fprintf(stderr, "[*] 触摸设备 %s  x[%d,%d] y[%d,%d]\n", m_path, m_xMin, m_xMax, m_yMin, m_yMax);
    return true;
}

void TouchReader::MapToScreen(int screenWidth, int screenHeight, int theta, int *outX, int *outY) const
{
    float xSpan = (float)(m_xMax - m_xMin);
    float ySpan = (float)(m_yMax - m_yMin);
    if (xSpan <= 0)
        xSpan = 1;
    if (ySpan <= 0)
        ySpan = 1;

    float fx = ((float)m_rawX - m_xMin) / xSpan;
    float fy = ((float)m_rawY - m_yMin) / ySpan;
    fx = fmaxf(0.0f, fminf(1.0f, fx));
    fy = fmaxf(0.0f, fminf(1.0f, fy));

    float px = fx, py = fy;

    if (theta == 90 || theta == 270)
    {
        // 屏幕相对触摸面板旋转了 90 度
        px = theta == 90 ? fy : 1.0f - fy;
        py = theta == 90 ? 1.0f - fx : fx;
    }
    else
    {
        if (theta == 180)
        {
            px = 1.0f - fx;
            py = 1.0f - fy;
        }
        // 触摸面板的自然方向与屏幕不一致时，交换两轴
        const bool rawLandscape = xSpan > ySpan;
        const bool screenLandscape = screenWidth > screenHeight;
        if (rawLandscape != screenLandscape && screenWidth != screenHeight)
        {
            float tmp = px;
            px = py;
            py = tmp;
        }
    }

    *outX = (int)(px * screenWidth);
    *outY = (int)(py * screenHeight);
}

int TouchReader::Read(int screenWidth, int screenHeight, int theta, Event *out)
{
    if (m_fd < 0)
        return 0;

    if (!m_queue.empty())
    {
        *out = m_queue.front();
        m_queue.pop_front();
        return 1;
    }

    input_event buffer[32];
    const int bytes = (int)read(m_fd, buffer, sizeof(buffer));
    if (bytes <= 0)
        return 0;

    const int count = bytes / (int)sizeof(input_event);
    for (int i = 0; i < count; ++i)
    {
        const input_event &ev = buffer[i];
        if (ev.type == EV_ABS)
        {
            if (ev.code == ABS_MT_SLOT)
            {
                m_slot = ev.value;
            }
            else if (ev.code == ABS_MT_TRACKING_ID && m_slot == 0)
            {
                if (ev.value >= 0)
                {
                    if (!m_down)
                    {
                        m_down = true;
                        m_pendingDown = true;
                    }
                }
                else if (m_down)
                {
                    m_down = false;
                    m_pendingUp = true;
                }
            }
            else if (ev.code == ABS_MT_POSITION_X && m_slot == 0)
            {
                m_rawX = ev.value;
                if (m_down && !m_pendingDown)
                    m_moved = true;
            }
            else if (ev.code == ABS_MT_POSITION_Y && m_slot == 0)
            {
                m_rawY = ev.value;
                if (m_down && !m_pendingDown)
                    m_moved = true;
            }
            else if (ev.code == ABS_X)
            {
                m_rawX = ev.value;
                if (m_down && !m_pendingDown)
                    m_moved = true;
            }
            else if (ev.code == ABS_Y)
            {
                m_rawY = ev.value;
                if (m_down && !m_pendingDown)
                    m_moved = true;
            }
        }
        else if (ev.type == EV_KEY && (ev.code == BTN_TOUCH || ev.code == BTN_TOOL_FINGER))
        {
            if (ev.value == 1 && !m_down)
            {
                m_down = true;
                m_pendingDown = true;
            }
            else if (ev.value == 0 && m_down)
            {
                m_down = false;
                m_pendingUp = true;
            }
        }
        else if (ev.type == EV_SYN && ev.code == SYN_REPORT)
        {
            Event e{};
            MapToScreen(screenWidth, screenHeight, theta, &e.x, &e.y);
            if (m_pendingUp)
            {
                e.action = 2;
                m_pendingUp = false;
                m_moved = false;
                m_queue.push_back(e);
            }
            else if (m_pendingDown)
            {
                e.action = 0;
                m_pendingDown = false;
                m_queue.push_back(e);
            }
            else if (m_moved && m_down)
            {
                e.action = 1;
                m_moved = false;
                m_queue.push_back(e);
            }
        }
    }

    if (m_queue.empty())
        return 0;

    *out = m_queue.front();
    m_queue.pop_front();
    return 1;
}
