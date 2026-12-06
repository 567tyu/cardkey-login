#pragma once

#include <cstdint>

namespace shot
{
    // 异步截屏并在给定矩形内采样背景色（root 下调用 screencap）
    void Request(float x0, float y0, float x1, float y1);

    // 取回采样结果；返回 true 表示有新颜色
    bool Poll(uint32_t &color);
}
