#pragma once

#include <deque>

/**
 * 触摸读取：直接读 /dev/input/event*（需要 root）。
 * 兼容两种常见上报方式：
 *   1) BTN_TOUCH / BTN_TOOL_FINGER 表示按下抬起（老式）
 *   2) ABS_MT_TRACKING_ID >= 0 表示按下、-1 表示抬起（新式，很多机器只有这个）
 * 同时支持 ABS_MT_POSITION_X/Y 与老的 ABS_X/ABS_Y。
 */
class TouchReader
{
public:
    struct Event
    {
        int action; // 0 = down, 1 = move, 2 = up
        int x;
        int y;
    };

    bool Init();
    int Read(int screenWidth, int screenHeight, int theta, Event *out);
    const char *DevicePath() const { return m_path; }

private:
    int m_fd = -1;
    char m_path[128] = {0};
    int m_xMin = 0, m_xMax = 0, m_yMin = 0, m_yMax = 0;
    bool m_hasMt = false;

    int m_slot = 0;
    int m_rawX = 0, m_rawY = 0;
    bool m_down = false;
    bool m_pendingDown = false;
    bool m_pendingUp = false;
    bool m_moved = false;
    std::deque<Event> m_queue;

    void MapToScreen(int screenWidth, int screenHeight, int theta, int *outX, int *outY) const;
};
