#include "scan.h"

#include <android/log.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#define LOG_TAG "ImGuiCN"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace
{
    std::mutex g_mutex;
    std::vector<scan::Box> g_boxes;
    std::string g_status = "未扫描";
    std::atomic<bool> g_busy{false};
    std::atomic<unsigned> g_seq{0};

    std::chrono::steady_clock::time_point g_last{};
    constexpr int kIntervalMs = 20;

    const char *kDumpPath = "/data/local/tmp/imgui_ui.xml";
    const char *kDaemonFile = "/data/local/tmp/imgui_boxes.bin";
    const char *kDaemonLog = "/data/local/tmp/imgui_a11yd.log";

    pid_t g_daemonPid = -1;
    bool g_daemonTried = false;
    std::atomic<bool> g_daemonOk{false};
    std::chrono::steady_clock::time_point g_daemonStart{};
    std::chrono::steady_clock::time_point g_fileUpdate{};
    long long g_fileNs = -1;
    long long g_fileSize = -1;
    int g_intervalMs = 0;

    std::string Attr(const std::string &tag, const char *name)
    {
        const std::string key = std::string(name) + "=\"";
        size_t pos = tag.find(key);
        if (pos == std::string::npos)
            return "";
        pos += key.size();
        size_t end = tag.find('"', pos);
        if (end == std::string::npos)
            return "";
        return tag.substr(pos, end - pos);
    }

    std::string TruncateUtf8(const std::string &text, size_t maxBytes)
    {
        if (text.size() <= maxBytes)
            return text;
        size_t cut = maxBytes;
        while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80)
            --cut;
        return text.substr(0, cut) + "…";
    }

    std::string ShortClass(const std::string &cls)
    {
        size_t pos = cls.rfind('.');
        return pos == std::string::npos ? cls : cls.substr(pos + 1);
    }

    bool ReadFile(const char *path, std::string &out)
    {
        FILE *file = fopen(path, "rb");
        if (!file)
            return false;
        fseek(file, 0, SEEK_END);
        long size = ftell(file);
        fseek(file, 0, SEEK_SET);
        if (size <= 0)
        {
            fclose(file);
            return false;
        }
        out.resize((size_t)size);
        size_t readBytes = fread(&out[0], 1, (size_t)size, file);
        fclose(file);
        out.resize(readBytes);
        return readBytes > 0;
    }

    bool DumpHierarchy()
    {
        const char *commands[] = {
            "/system/bin/uiautomator dump --compressed /data/local/tmp/imgui_ui.xml 2>&1",
            "/system/bin/uiautomator dump /data/local/tmp/imgui_ui.xml 2>&1",
        };
        for (const char *cmd : commands)
        {
            FILE *pipe = popen(cmd, "r");
            if (!pipe)
                continue;
            char buffer[512];
            std::string output;
            while (fgets(buffer, sizeof(buffer), pipe))
                output += buffer;
            int code = pclose(pipe);
            LOGI("uiautomator: %s", output.c_str());
            if (code == 0)
                return true;
        }
        return false;
    }

    void Parse(const std::string &xml, std::vector<scan::Box> &boxes)
    {
        std::set<std::string> seen;
        size_t pos = 0;
        while ((pos = xml.find("<node", pos)) != std::string::npos)
        {
            size_t end = xml.find('>', pos);
            if (end == std::string::npos)
                break;
            std::string tag = xml.substr(pos, end - pos);
            pos = end + 1;

            std::string bounds = Attr(tag, "bounds");
            int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            if (bounds.empty() || sscanf(bounds.c_str(), "[%d,%d][%d,%d]", &x0, &y0, &x1, &y1) != 4)
                continue;

            int w = x1 - x0;
            int h = y1 - y0;
            if (w < 12 || h < 12)
                continue;

            std::string label = Attr(tag, "text");
            if (label.empty())
                label = Attr(tag, "content-desc");
            const std::string clickable = Attr(tag, "clickable");
            if (label.empty())
            {
                if (clickable != "true")
                    continue;
                label = ShortClass(Attr(tag, "class"));
            }
            if (label.empty())
                continue;

            std::string key = bounds;
            if (!seen.insert(key).second)
                continue;

            scan::Box box;
            box.x0 = (float)x0;
            box.y0 = (float)y0;
            box.x1 = (float)x1;
            box.y1 = (float)y1;
            box.label = TruncateUtf8(label, 36);
            boxes.push_back(box);

            if (boxes.size() >= 60)
                break;
        }
    }

    void Worker()
    {
        // 注意：这里刻意不清空 g_boxes，避免"扫描中闪一下"。
        std::vector<scan::Box> boxes;
        std::string status;
        const auto begin = std::chrono::steady_clock::now();

        if (!DumpHierarchy())
        {
            status = "扫描失败：uiautomator 不可用";
        }
        else
        {
            std::string xml;
            if (!ReadFile(kDumpPath, xml) || xml.empty())
            {
                status = "扫描失败：没有读到界面结构";
            }
            else
            {
                Parse(xml, boxes);
                const int cost = (int)std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now() - begin).count();
                char text[96];
                snprintf(text, sizeof(text), "已标注 %d 个控件 · %dms/次", (int)boxes.size(), cost);
                status = text;
                if (boxes.empty())
                    status = "没找到可标注的控件";
            }
        }

        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_boxes.swap(boxes);
            g_status = status;
        }
        g_seq.fetch_add(1);
        g_busy = false;
    }

    // ---------------- 极速模式：读取常驻进程产的二进制框数据 ----------------
    inline unsigned int Rd32(const unsigned char *p)
    {
        return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) |
               ((unsigned int)p[2] << 8) | (unsigned int)p[3];
    }

    inline unsigned int Rd16(const unsigned char *p)
    {
        return ((unsigned int)p[0] << 8) | (unsigned int)p[1];
    }

    bool ParseDaemon(const std::string &data, std::vector<scan::Box> &boxes)
    {
        const size_t n = data.size();
        const unsigned char *p = (const unsigned char *)data.data();
        if (n < 8 || Rd32(p) != 0x49425831)
            return false;

        const unsigned int count = Rd32(p + 4);
        if (count > 400)
            return false;

        size_t off = 8;
        for (unsigned int i = 0; i < count; i++)
        {
            if (off + 18 > n)
                return false;
            scan::Box box;
            box.x0 = (float)(int)Rd32(p + off);
            box.y0 = (float)(int)Rd32(p + off + 4);
            box.x1 = (float)(int)Rd32(p + off + 8);
            box.y1 = (float)(int)Rd32(p + off + 12);
            const unsigned int len = Rd16(p + off + 16);
            off += 18;
            if (off + len > n)
                return false;
            box.label.assign((const char *)p + off, len);
            off += len;
            boxes.push_back(box);
        }
        return true;
    }


    std::string ReadLogTail(size_t maxBytes)
    {
        std::string data;
        if (!ReadFile(kDaemonLog, data) || data.empty())
            return "";
        if (data.size() > maxBytes)
            data = data.substr(data.size() - maxBytes);
        size_t nl = data.rfind('\n');
        while (nl != std::string::npos && nl + 1 >= data.size())
        {
            data.erase(nl);
            nl = data.rfind('\n');
        }
        const size_t last = data.rfind('\n');
        std::string line = last == std::string::npos ? data : data.substr(last + 1);
        return TruncateUtf8(line, 56);
    }

    bool RefreshFromDaemon()
    {
        struct stat st;
        if (stat(kDaemonFile, &st) != 0 || st.st_size < 8)
            return false;

        const long long ns = (long long)st.st_mtim.tv_sec * 1000000000LL + (long long)st.st_mtim.tv_nsec;
        if (ns == g_fileNs && (long long)st.st_size == g_fileSize)
            return false;

        std::string data;
        if (!ReadFile(kDaemonFile, data))
            return false;

        std::vector<scan::Box> boxes;
        if (!ParseDaemon(data, boxes))
            return false;

        const auto now = std::chrono::steady_clock::now();
        const int delta = (int)std::chrono::duration_cast<std::chrono::milliseconds>(now - g_fileUpdate).count();
        if (delta > 0 && delta < 2000)
            g_intervalMs = g_intervalMs == 0 ? delta : (g_intervalMs * 3 + delta) / 4;

        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_boxes.swap(boxes);
            char text[96];
            if (g_intervalMs > 0)
                snprintf(text, sizeof(text), "已标注 %d 个控件 · 极速 %dms", (int)g_boxes.size(), g_intervalMs);
            else
                snprintf(text, sizeof(text), "已标注 %d 个控件 · 极速", (int)g_boxes.size());
            g_status = text;
        }
        g_seq.fetch_add(1);

        g_fileNs = ns;
        g_fileSize = (long long)st.st_size;
        g_fileUpdate = now;
        return true;
    }
} // namespace

namespace scan
{
    void Request()
    {
        if (g_busy.exchange(true))
            return;
        std::thread(Worker).detach();
    }

    void Snapshot(std::vector<Box> &boxes, std::string &status)
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        boxes = g_boxes;
        status = g_status;
    }

    bool Busy()
    {
        return g_busy.load();
    }

    unsigned Seq()
    {
        return g_seq.load();
    }

    void StartDaemon(const char *jarPath)
    {
        if (g_daemonTried)
            return;
        g_daemonTried = true;

        if (!jarPath || !*jarPath)
            return;
        struct stat st;
        if (stat(jarPath, &st) != 0 || st.st_size <= 0)
        {
            LOGI("没有极速模式 jar，走 uiautomator");
            return;
        }

        unlink(kDaemonFile);
        unlink(kDaemonLog);

        const char *exeCandidates[] = {"/system/bin/app_process64", "/system/bin/app_process"};
        const char *exePath = nullptr;
        for (const char *candidate : exeCandidates)
        {
            if (access(candidate, X_OK) == 0)
            {
                exePath = candidate;
                break;
            }
        }
        if (!exePath)
        {
            LOGI("找不到 app_process，走 uiautomator");
            return;
        }

        std::string classPath = std::string(jarPath) + ":/system/framework/uiautomator.jar";
        const char *extraJars[] = {"/system/framework/android.test.base.jar",
                                   "/system/framework/android.test.runner.jar"};
        for (const char *extra : extraJars)
        {
            if (access(extra, R_OK) == 0)
                classPath += std::string(":") + extra;
        }

        const pid_t pid = fork();
        if (pid < 0)
        {
            LOGE("fork 失败");
            return;
        }
        if (pid == 0)
        {
            setenv("CLASSPATH", classPath.c_str(), 1);
            const int devnull = open("/dev/null", O_RDONLY);
            if (devnull >= 0)
            {
                dup2(devnull, 0);
                close(devnull);
            }
            // stdout/stderr 落到日志，启动失败才有据可查
            const int logFd = open(kDaemonLog, O_WRONLY | O_CREAT | O_APPEND, 0600);
            if (logFd >= 0)
            {
                dup2(logFd, 1);
                dup2(logFd, 2);
                close(logFd);
            }
            execl(exePath, "app_process", "/system/bin",
                  "--nice-name=imgui_a11yd", "A11yD", (char *)nullptr);
            _exit(127);
        }

        g_daemonPid = pid;
        g_daemonStart = std::chrono::steady_clock::now();
        g_fileUpdate = g_daemonStart;
        LOGI("极速模式进程已启动 pid=%d", (int)pid);
    }

    void StopDaemon()
    {
        if (g_daemonPid > 0)
        {
            kill(g_daemonPid, SIGKILL);
            int status = 0;
            waitpid(g_daemonPid, &status, 0);
            LOGI("极速模式进程已结束 status=%d", status);
            g_daemonPid = -1;
        }
        g_daemonOk = false;
    }

    bool DaemonActive()
    {
        return g_daemonOk.load();
    }

    void Tick(bool enabled)
    {
        if (!enabled)
            return;

        if (g_daemonPid > 0)
        {
            const bool fresh = RefreshFromDaemon();
            if (fresh)
                g_daemonOk = true;

            const auto now = std::chrono::steady_clock::now();
            int status = 0;
            const pid_t ret = waitpid(g_daemonPid, &status, WNOHANG);

            if (ret != 0)
            {
                g_daemonPid = -1;
                g_daemonOk = false;
                const std::string tail = ReadLogTail(600);
                std::lock_guard<std::mutex> lock(g_mutex);
                g_status = tail.empty() ? "极速模式不可用，已回退" : ("已回退：" + tail);
            }
            else if (!g_daemonOk && now - g_daemonStart > std::chrono::milliseconds(3000))
            {
                StopDaemon();
                const std::string tail = ReadLogTail(600);
                std::lock_guard<std::mutex> lock(g_mutex);
                g_status = tail.empty() ? "极速模式超时，已回退" : ("已回退：" + tail);
            }
            else if (g_daemonOk && now - g_fileUpdate > std::chrono::milliseconds(2500))
            {
                StopDaemon();
                std::lock_guard<std::mutex> lock(g_mutex);
                g_status = "极速模式卡住，已回退";
            }

            // 极速模式已经接管，就不再调 uiautomator
            if (g_daemonOk)
                return;
        }

        const auto now = std::chrono::steady_clock::now();
        if (now - g_last < std::chrono::milliseconds(kIntervalMs))
            return;
        if (g_busy.load())
            return;
        g_last = now;
        Request();
    }
} // namespace scan
