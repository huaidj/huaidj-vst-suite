# 验证记录

[English](VERIFICATION.md) · 简体中文

本页是 [VERIFICATION.md](VERIFICATION.md) 的简体中文译本；如有出入，以英文原文为准。

`Source/` 下的九个实现文件与冻结的 0.4.6 候选版本的 SHA-256 记录一致。[源码对照清单](SOURCE-PARITY.json) 记录了源文件哈希，以及每款效果器的两个 VST3 类 ID。

| 检查项 | 结果 |
| --- | --- |
| Windows x64 Release 配置与构建 | 五个 VST3 目标全部用 CMake 和 MSVC 19.44 针对 JUCE 9.0.1 构建成功 |
| VST3 身份 | JUCE 的 manifest 辅助工具加载了每个构建出的模块。五款产品名、厂商、版本、组件 ID 和控制器 ID 均与 0.4.6 参考版一致 |
| 字体声明 | 每个重建的插件包都包含准确的 Martian Mono OFL 声明。内嵌字体字节与冻结的美术资源记录一致 |
| 离线 DSP 测试 | 7/7 个 CTest 目标通过，覆盖生成输入、回归测试、Home、Motif、Fragment Reply 位置判定、Dub Relay 与 Tape Loom |
| DAW 与平台检查 | 本次源码构建审计只覆盖 Windows x64。DAW 音频、编辑器、自动化以及其他平台的检查不在审计范围内 |

可移植的构建方案替换了原机器上的本地构建路径，保留了 C++ 实现、插件代码、插件包标识符、DSP 模式与类标识符。重建的二进制文件与归档的 0.4.6 二进制文件的 SHA-256 不同。可发布的源码树只包含源码与声明文件；编译出的插件和原始构建或宿主日志留在单独的构建目录中。
