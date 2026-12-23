# HuaiDJ VST3 套件 0.4.6

[English](README.md) · 简体中文 · [繁體中文](README.zh-TW.md)

**面向音乐制作人与声音设计师的五款 VST3 音频效果器：把输入音频塑造成不断演化的颗粒、绵长声线、四小节应答、Dub 回声，以及磁带式的时间与音高运动。**

> [!NOTE]
> **源码版，不提供二进制下载。** 本仓库和 [v0.4.6 发布](https://github.com/huaidj/huaidj-vst-suite/releases/tag/v0.4.6) 只包含 C++ 源码、测试和声明文件，不提供编译好的 VST3 插件包、安装程序或其他二进制文件；请从源码构建。

**快速开始：** [构建五个 VST3 插件](#构建五个-vst3-插件) · [运行离线 DSP 测试](#运行离线-dsp-测试) · [查看验证记录](#验证记录)。

```mermaid
flowchart TB
    subgraph VST3["VST3 路径 · HUAIDJ_BUILD_VST3=ON"]
        host["VST3 宿主"] -->|"加载一个插件包"| bundle["VST3 插件包<br/>每款效果器一个"]
        bundle -->|"音频 + 走带信息"| proc["MasherProcessor<br/>Source/PluginProcessor.cpp"]
        proc <-->|"APVTS 参数 + 状态"| editor["MasherEditor<br/>Source/PluginEditor.cpp"]
        juce["JUCE 9.0.1 源码检出<br/>audio_processors · audio_utils · gui_extra"] -.-> proc
        juce -.-> editor
        five["5 个 CMake VST3 目标<br/>MASHER_MODE 0–4"] -->|"编译 + 链接"| bundle
        five -.->|"构建后复制"| notice["Resources/<br/>OFL-MartianMono.txt"]
    end
    subgraph tests["离线 DSP 路径 · BUILD_TESTING=ON"]
        generated["生成的测试输入<br/>tests/dsp_test_support.h"] --> ctest["7 个 CTest 可执行文件"]
    end
    dsp["huaidj_dsp 静态库<br/>Source/MasherDsp.cpp"]
    proc -->|"立体声缓冲 + Context"| dsp
    five -->|"链接 huaidj_dsp"| dsp
    ctest -->|"只链接 huaidj_dsp"| dsp
```

上图展示构建的源码结构：五个 VST3 目标在共享的 [Source/MasherDsp.cpp](Source/MasherDsp.cpp) 库之上编译 [Source/PluginProcessor.cpp](Source/PluginProcessor.cpp) 和 [Source/PluginEditor.cpp](Source/PluginEditor.cpp)，离线测试只链接这个库。它描述的是代码结构，不是 DAW 实测结果。

## 快速开始

构建前需要：

- **Windows x64** — 记录在案的 0.4.6 构建所使用的平台。其他平台未测试。
- **CMake 3.22 或更高版本**（`cmake_minimum_required(VERSION 3.22)`），以及支持 **C++20** 的编译器。记录在案的构建使用 MSVC 19.44 的 Release 配置。
- 位于指定提交 `e18f7f506c0b96f2c738a0bcd7fe6467a5005ad8` 的 **[JUCE 9.0.1](https://github.com/juce-framework/JUCE/tree/e18f7f506c0b96f2c738a0bcd7fe6467a5005ad8)** 源码检出，通过 `HUAIDJ_JUCE_PATH` 传入。本仓库不包含 JUCE。
- 运行构建出的效果器需要一个 VST3 宿主。构建插件或运行离线 DSP 测试不需要宿主。

### 构建五个 VST3 插件

在仓库根目录执行以下命令，JUCE 路径请换成你自己检出、位于指定提交的目录（Windows 上可使用 `C:/src/JUCE` 这样的绝对路径）：

```sh
cmake -S . -B build -DHUAIDJ_BUILD_VST3=ON -DHUAIDJ_JUCE_PATH="/absolute/path/to/JUCE"
cmake --build build --config Release --parallel 2
```

`HUAIDJ_BUILD_VST3` 默认为 `OFF`。设为 `ON` 时，CMake 会加入 JUCE 检出，并为每款效果器定义一个 VST3 目标（见 [CMakeLists.txt](CMakeLists.txt) 中的 `huaidj_effect`）。如果 `HUAIDJ_JUCE_PATH` 为空或其下没有 `CMakeLists.txt`，配置阶段会报错停止。构建完成后，CMake 会把 `licenses/OFL-MartianMono.txt` 复制到 VST3 输出旁的 `Resources` 目录（`../Resources`）。

**首个可观察的成功结果：** CMake 构建出全部五个 VST3 目标——`MasherSampleMorph`、`MasherDeepCurrent`、`MasherFragmentReply`、`MasherDubRelay` 和 `MasherTapeLoom`——并在选定的构建目录下写出各自的 `.vst3` 插件包。记录在案的 0.4.6 审计显示，五个目标均在 Windows x64 Release、MSVC 19.44 和 JUCE 9.0.1 下构建成功。

CMake 不会安装插件（`COPY_PLUGIN_AFTER_BUILD FALSE`）；请让宿主指向构建出的插件包，或自行复制到宿主使用的 VST3 目录。在 DAW 中加载构建出的插件不在记录在案的验证范围内；请参阅下文的「限制与未验证范围」。

### 运行离线 DSP 测试

DSP 测试只需要 CMake 和支持 C++20 的编译器。测试使用生成的输入，不需要 JUCE、音频设备或 DAW。

```sh
cmake -S . -B build-dsp -DHUAIDJ_BUILD_VST3=OFF
cmake --build build-dsp --config Release --parallel 2
ctest --test-dir build-dsp -C Release --output-on-failure
```

**首个可观察的成功结果：** `ctest` 报告 7/7 项测试通过。七个目标是 `huaidj_dsp_tests`、`huaidj_dsp_regressions`、`huaidj_home_dsp_tests`、`huaidj_motif_dsp_tests`、`huaidj_fragment_position_tests`、`huaidj_dub_dsp_tests` 和 `huaidj_tape_dsp_tests`。记录在案的 0.4.6 审计覆盖生成输入、回归测试、Home、Motif、Fragment Reply 位置判定、Dub Relay 与 Tape Loom。这些是数值检查，不是听感测试或 VST 宿主测试。

## 五款效果器

每个目标构建一款效果器。「用途」一列译自编辑器中显示的说明。

| 效果器 | 用途 | CMake 目标 | VST3 代码 |
| --- | --- | --- | --- |
| Sample Morph | 将现场输入捕捉为不断演化的颗粒 | `MasherSampleMorph` | `Msmp` |
| Deep Current | 为持续音频塑造绵长轮廓 | `MasherDeepCurrent` | `Mcur` |
| Fragment Reply | 用四小节捕捉，再用四小节应答 | `MasherFragmentReply` | `Mfrg` |
| Dub Relay | 两段距离，敲击之间留出空间 | `MasherDubRelay` | `Mdub` |
| Tape Loom | 富有弹性的时间与游走的音高 | `MasherTapeLoom` | `Mtpl` |

五款效果器都使用 `Mshr` 厂商码，以及 [SOURCE-PARITY.json](SOURCE-PARITY.json) 中列出的 `local.masher.*` 插件包 ID。

在编辑器中，**Help / ?** 会打开内置手册。手册语言可设为 Auto (Windows UI)、中文、English 或 中英双语 / Both；主题选项可在 Night 与 Day 之间切换插件界面。这些是 [Source/PluginEditor.cpp](Source/PluginEditor.cpp) 中的源码行为；记录在案的审计未在 DAW 中实际运行编辑器。

## 验证记录

验证记录见 [VERIFICATION.md](VERIFICATION.md)（英文原文）和 [VERIFICATION.zh-CN.md](VERIFICATION.zh-CN.md)（简体中文译本）；[SOURCE-PARITY.json](SOURCE-PARITY.json) 列出 `Source/` 下九个冻结文件的 SHA-256，以及每款效果器的两个 VST3 类 ID。

| 检查项 | 0.4.6 记录结果 |
| --- | --- |
| Windows x64 Release 配置与构建 | 五个 VST3 目标全部用 CMake 和 MSVC 19.44 针对 JUCE 9.0.1 构建成功 |
| VST3 身份 | JUCE 的 manifest 辅助工具加载了每个构建出的模块；五款产品名、厂商、版本、组件 ID 和控制器 ID 均与 0.4.6 参考版一致 |
| 字体声明 | 每个重建的插件包都包含准确的 Martian Mono OFL 声明；内嵌字体字节与冻结记录一致 |
| 离线 DSP 测试 | 7/7 个 CTest 目标通过 |
| DAW 与平台检查 | 仅 Windows x64；DAW 音频、编辑器、自动化和其他平台不在审计范围内 |

审计记录还说明：重建的二进制文件与归档的 0.4.6 二进制文件 SHA-256 不同；编译出的插件、原始构建日志或宿主日志留在单独的构建目录中。本源码树不包含这些二进制文件或日志。

## 限制与未验证范围

- **没有 DAW 测试。** 记录在案的审计完成了插件构建和 VST3 身份检查。DAW 中的音频输出、编辑器行为、自动化和宿主兼容性均未测试；构建成功、类 ID 一致，并不能说明某个具体宿主会如何加载或运行这些效果器。
- **仅 Windows x64。** 其他平台、架构和编译器没有记录结果。这套 CMake 构建方案也许能在其他平台工作，但本仓库不宣称这类兼容性。
- **数值测试，不是听感测试。** 离线测试比较生成信号，不评价音质、工程中的音乐表现，也不评价这些效果器在真实素材上的听感。
- **仅立体声、8–192 kHz。** 处理器只支持立体声输入和输出，并把 8 kHz–192 kHz 之外的采样率视为不支持；在这些情况下，`processBlock` 会直接返回（干声直通）、不做处理。这是源码层面的行为，不是实测的宿主兼容矩阵。
- **没有二进制文件。** 插件二进制、宿主采集记录和音频素材不在本源码版本内。`v0.4.6` 是纯源码发布，不附带编译好的插件包或安装程序。

## 帮助与贡献

构建问题、文档错误和可复现的 bug 请提交到 [GitHub Issues](https://github.com/huaidj/huaidj-vst-suite/issues)。请附上平台、编译器、CMake 和 JUCE 版本、执行的命令以及完整报错文本。请使用合成的测试音频，并删除日志中的个人路径；不要上传私人录音、工程文件或凭据。

欢迎通过 Pull Request 提交文档、测试和源码修复。请保持改动聚焦，说明运行了哪些命令、得到什么输出，并告知是否在 VST3 宿主中试过。本仓库只有源码，请勿附带编译好的插件。

## 许可与第三方声明

HuaiDJ VST3 套件的源码采用 [AGPL-3.0-only](LICENSE) 许可。内嵌的 Martian Mono 字体保留 [SIL Open Font License 1.1](licenses/OFL-MartianMono.txt)。JUCE 9.0.1 是外部依赖，在本源码版本中按 AGPLv3 使用；原始构建使用了 Audio Plugin Coder 1.8.0，其 [MIT 声明](licenses/APC-MIT.txt) 继续保留。第三方来源见 [NOTICE.md](NOTICE.md) 和 [JUCE 9.0.1 许可声明](licenses/JUCE-9.0.1.md)。

© 2026 坏DJ
