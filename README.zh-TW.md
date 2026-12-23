# HuaiDJ VST3 套件 0.4.6

[English](README.md) · [简体中文](README.zh-CN.md) · 繁體中文

五款 HuaiDJ 音訊效果器共用 DSP 核心與原生 JUCE 編輯器。本原始碼版本保留已驗證的 0.4.6 C++ 實作、VST3 類別 ID、廠商碼 `Mshr` 與原有套件 ID。

- Sample Morph
- Deep Current
- Fragment Reply
- Dub Relay
- Tape Loom

## 建置

需要 C++20、CMake 3.22 以上，以及 [JUCE 9.0.1](https://github.com/juce-framework/JUCE/tree/e18f7f506c0b96f2c738a0bcd7fe6467a5005ad8) 的指定提交 `e18f7f506c0b96f2c738a0bcd7fe6467a5005ad8`。

```sh
cmake -S . -B build -DHUAIDJ_BUILD_VST3=ON -DHUAIDJ_JUCE_PATH="/absolute/path/to/JUCE"
cmake --build build --config Release --parallel 2
```

驗證環境為 Windows x64。產物位於指定的建置目錄，由宿主使用者選擇安裝方式。

## 驗證

五款在 Windows x64 均已重建，十個元件及控制器類別 ID 全部和 0.4.6 參考版相符，七項離線 DSP 測試全過。這批重建尚未在 Ableton Live 或 macOS 驗收。詳見[建置與測試紀錄](VERIFICATION.md)和[原始碼對照清單](SOURCE-PARITY.json)。

## 授權

HuaiDJ 套件原始碼採 [AGPL-3.0-only](LICENSE)。Martian Mono 字型維持 SIL OFL 1.1，第三方來源詳見 [NOTICE](NOTICE.md)。
