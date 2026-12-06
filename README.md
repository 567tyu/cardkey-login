# 卡密登录 · MD3 卡片 + 搜狗风格键盘

<img src="docs/screen_login.png" width="270"> <img src="docs/screen_typing.png" width="270"> <img src="docs/screen_error.png" width="270"> <img src="docs/screen_success.png" width="270">

一键包：`cardlogin.sh`（arm64 / armv7 + 字体全部内嵌，1.6MB，`sh` 直接跑）

同一个原生悬浮层内核（SurfaceFlinger 建 Surface + EGL + Dear ImGui 自绘），不装 APK，`sh` 启动。

## 运行

```sh
su -c 'sh cardlogin.sh'
```

或直接用仓库里的可执行文件：

```sh
adb push dist /data/local/tmp/cardlogin
adb shell su -c "chmod 755 /data/local/tmp/cardlogin/cardlogin && /data/local/tmp/cardlogin/cardlogin /data/local/tmp/cardlogin/font.ttf"
```

屏幕盖一层暗色遮罩，中间是 Material 3 卡片，底部是内置键盘。

## 交互

| 位置 | 行为 |
|---|---|
| 键盘字母/数字 | 输入字符，超长按 32 位截断 |
| ⇧ | 单击切大写一次；连续两下（0.32s 内）锁定大写 |
| ⌫ | 点一下删一个；按住 0.4s 后每 55ms 连删 |
| 符 / 123 / ABC | 字母页与数字符号页互切 |
| 候选栏 | 显示最近验证通过的卡密（最多 3 个），点一下直接填入 |
| 候选栏右侧 ⌄ | 收起键盘 |
| 输入框 | 点一下重新唤起键盘 |
| 验证 / 验证并进入 | 提交校验 |
| 卡片右上 × | 退出 |

输入框右侧的 ⊗ 清空全部内容。

## 校验

- 默认卡密：`123456`
- 想换：把新卡密写一行到 `/data/local/tmp/cardkey.txt`，优先级高于默认值。

通过后：写入 `/data/local/tmp/cardkey_license`，记录到 `/data/local/tmp/cardkey_history`，
显示「验证成功」1.85 秒后自动关闭窗口。失败时输入框抖动、边框变红、提示「卡密错误，请重新输入」。

## 设计说明

- **MD3 部分**：深色令牌（surface `#1D1B20`、primary `#D0BCFF`）、28dp 卡片圆角、描边式文本输入框（浮动标签、聚焦 2dp 主色描边、错误态换 error 色）、全圆角主按钮、线性进度条、涟漪反馈。
- **键盘部分**（对齐搜狗输入法的手感）：顶部候选栏（首候选高亮）、26 键 QWERTY、功能键浅一档、键帽底部 1.2dp 投影、按下变亮、退格与回车的图形键、底部一行「符 / 123 / 空格 / 验证」。
- 全部用 `ImDrawList` 画，没有用 ImGui 的控件，所以样式完全可控。

## 目录

```
CardKeyLogin/
├─ src/main.cpp      # Surface / EGL / 触摸线程 / 渲染循环
├─ src/ui.cpp        # 这个界面（布局、输入、绘制）
├─ src/ui.h
├─ tools/preview.cpp # 桌面软件光栅化预览（不参与设备构建）
├─ assets/font.ttf   # 383 字形的中文字体子集（60KB）
├─ dist/             # arm64 + armv7 可执行文件与字体
└─ build/            # NDK 构建产物
```

## 重新编译

```sh
NDK=$HOME/Android/Sdk/ndk/29.0.14206865
cmake -S . -B build/arm64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 -DCMAKE_BUILD_TYPE=Release
cmake --build build/arm64
```

## 已知限制

- 需要 root：创建系统级 Surface 与读 `/dev/input` 都要权限。
- 输入只支持 ASCII：这个悬浮层没有 Activity/IME，调不出系统输入法，所以中文打不进去（卡密本身也不该是中文）。
- 触摸是「旁听」的：点键盘时事件也会落到下层 App，激活期间建议先在桌面操作。
- 键盘是自绘的，没有联想词/云输入；候选栏只是「最近使用」。

## 依赖

Dear ImGui 1.91.9b（MIT），源码已放在 `third_party/imgui`，只保留了 OpenGL3 后端。
