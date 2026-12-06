#pragma once

#include <string>
#include <vector>

namespace scan
{
    struct Box
    {
        float x0, y0, x1, y1;
        std::string label;
    };

    // 触发一次屏幕控件扫描（后台线程，root 下调用 uiautomator dump）
    void Request();

    // 取当前结果快照；返回 true 表示有内容可画
    void Snapshot(std::vector<Box> &boxes, std::string &status);

    bool Busy();

    // 每次成功更新一次自增，用于 UI 判断是否来了新数据
    unsigned Seq();

    // 每帧调用：enabled 为真时保证一直有扫描在跑
    void Tick(bool enabled);

    // 极速模式：常驻 app_process 无障碍取框进程
    void StartDaemon(const char *jarPath);
    void StopDaemon();
    bool DaemonActive();
}
