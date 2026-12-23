# HuaiDJ VST3 套件 0.4.6

[English](README.md) · [简体中文](README.zh-CN.md) · 繁體中文

**為音樂製作人與聲音設計師打造的五款 VST3 音訊效果器：把來源音訊塑造成不斷演化的顆粒、綿長聲線、四小節回應、Dub 回聲，以及磁帶式的時間與音高運動。**

> [!NOTE]
> **原始碼版，不提供二進位下載。** 本儲存庫與 [v0.4.6 發行版](https://github.com/huaidj/huaidj-vst-suite/releases/tag/v0.4.6) 僅包含 C++ 原始碼、測試與聲明檔案。這裡不提供編譯好的 VST3 外掛包、安裝程式或其他二進位資產；請從原始碼建置這些外掛。

**快速開始：** [建置五個 VST3 外掛](#建置五個-vst3-外掛) · [執行離線 DSP 測試](#執行離線-dsp-測試) · [查看驗證紀錄](#驗證紀錄)。

```mermaid
flowchart TB
    subgraph VST3["VST3 路徑 · HUAIDJ_BUILD_VST3=ON"]
        host["VST3 宿主"] -->|"載入單一外掛包"| bundle["VST3 外掛包<br/>每款效果器一個"]
        bundle -->|"音訊 + 走帶資訊"| proc["MasherProcessor<br/>Source/PluginProcessor.cpp"]
        proc <-->|"APVTS 參數 + 狀態"| editor["MasherEditor<br/>Source/PluginEditor.cpp"]
        juce["JUCE 9.0.1 原始碼檢出<br/>audio_processors · audio_utils · gui_extra"] -.-> proc
        juce -.-> editor
        five["5 個 CMake VST3 目標<br/>MASHER_MODE 0–4"] -->|"編譯 + 連結"| bundle
        five -.->|"建置後複製"| notice["Resources/<br/>OFL-MartianMono.txt"]
    end
    subgraph tests["離線 DSP 路徑 · BUILD_TESTING=ON"]
        generated["產生的測試輸入<br/>tests/dsp_test_support.h"] --> ctest["7 個 CTest 執行檔"]
    end
    dsp["huaidj_dsp 靜態函式庫<br/>Source/MasherDsp.cpp"]
    proc -->|"立體聲緩衝區 + Context"| dsp
    five -->|"連結 huaidj_dsp"| dsp
    ctest -->|"只連結 huaidj_dsp"| dsp
```

上圖展示建置的原始碼結構：五個 VST3 目標編譯 [Source/PluginProcessor.cpp](Source/PluginProcessor.cpp) 與 [Source/PluginEditor.cpp](Source/PluginEditor.cpp)，並以共享的 [Source/MasherDsp.cpp](Source/MasherDsp.cpp) 函式庫為基礎；離線測試只連結該函式庫。它描述的是程式碼結構，不是 DAW 實測結果。

## 快速開始

建置前需要：

- **Windows x64** — 留有紀錄的 0.4.6 建置所使用的平台。其他平台未經測試。
- **CMake 3.22 或更新版本**（`cmake_minimum_required(VERSION 3.22)`），以及支援 **C++20** 的編譯器。留有紀錄的建置使用 MSVC 19.44 的 Release 設定。
- 位於指定提交 `e18f7f506c0b96f2c738a0bcd7fe6467a5005ad8` 的 **[JUCE 9.0.1](https://github.com/juce-framework/JUCE/tree/e18f7f506c0b96f2c738a0bcd7fe6467a5005ad8)** 原始碼檢出，透過 `HUAIDJ_JUCE_PATH` 傳入。本儲存庫不包含 JUCE。
- 一個用來執行建置成果的 VST3 宿主。建置外掛或執行離線 DSP 測試不需要宿主。

### 建置五個 VST3 外掛

在儲存庫根目錄執行以下命令，JUCE 路徑請換成你自己檢出、位於指定提交的目錄（Windows 上可使用 `C:/src/JUCE` 這樣的絕對路徑）：

```sh
cmake -S . -B build -DHUAIDJ_BUILD_VST3=ON -DHUAIDJ_JUCE_PATH="/absolute/path/to/JUCE"
cmake --build build --config Release --parallel 2
```

`HUAIDJ_BUILD_VST3` 預設為 `OFF`。設為 `ON` 時，CMake 會加入 JUCE 檢出，並為每款效果器定義一個 VST3 目標（見 [CMakeLists.txt](CMakeLists.txt) 中的 `huaidj_effect`）。如果 `HUAIDJ_JUCE_PATH` 為空或其下沒有 `CMakeLists.txt`，設定階段會報錯停止。建置完成後，CMake 會把 `licenses/OFL-MartianMono.txt` 複製到 VST3 輸出旁的 `Resources` 目錄（`../Resources`）。

**第一個可觀察的成功結果：** CMake 建置出全部五個 VST3 目標——`MasherSampleMorph`、`MasherDeepCurrent`、`MasherFragmentReply`、`MasherDubRelay` 和 `MasherTapeLoom`——並在選定的建置目錄下寫出各自的 `.vst3` 外掛包。留有紀錄的 0.4.6 稽核顯示，五個目標都在 Windows x64 Release、MSVC 19.44 與 JUCE 9.0.1 下建置成功。

CMake 不會安裝外掛（`COPY_PLUGIN_AFTER_BUILD FALSE`）；請讓宿主指向建置出的外掛包，或自行複製到宿主使用的 VST3 目錄。在 DAW 中載入建置出的外掛不在留有紀錄的驗證範圍內；請參閱下文的「限制與未驗證範圍」。

### 執行離線 DSP 測試

DSP 測試只需要 CMake 與支援 C++20 的編譯器。測試使用產生的輸入，不需要 JUCE、音訊裝置或 DAW。

```sh
cmake -S . -B build-dsp -DHUAIDJ_BUILD_VST3=OFF
cmake --build build-dsp --config Release --parallel 2
ctest --test-dir build-dsp -C Release --output-on-failure
```

**第一個可觀察的成功結果：** `ctest` 回報 7/7 項測試通過。七個目標是 `huaidj_dsp_tests`、`huaidj_dsp_regressions`、`huaidj_home_dsp_tests`、`huaidj_motif_dsp_tests`、`huaidj_fragment_position_tests`、`huaidj_dub_dsp_tests` 和 `huaidj_tape_dsp_tests`。留有紀錄的 0.4.6 稽核涵蓋產生的輸入、回歸測試、Home、Motif、Fragment Reply 位置判定、Dub Relay 與 Tape Loom。這些是數值檢查，不是聽感測試或 VST 宿主測試。

## 五款效果器

每個目標建置一款效果器。「用途」一欄譯自該效果器編輯器中顯示的說明。

| 效果器 | 用途 | CMake 目標 | VST3 代碼 |
| --- | --- | --- | --- |
| Sample Morph | 將現場輸入捕捉為不斷演化的顆粒 | `MasherSampleMorph` | `Msmp` |
| Deep Current | 為持續音訊塑造綿長輪廓 | `MasherDeepCurrent` | `Mcur` |
| Fragment Reply | 用四小節捕捉，再用四小節回應 | `MasherFragmentReply` | `Mfrg` |
| Dub Relay | 兩段距離，敲擊之間留出空間 | `MasherDubRelay` | `Mdub` |
| Tape Loom | 富有彈性的時間與游移的音高 | `MasherTapeLoom` | `Mtpl` |

五款效果器都使用 `Mshr` 廠商碼，以及 [SOURCE-PARITY.json](SOURCE-PARITY.json) 中列出的 `local.masher.*` 外掛包 ID。

在編輯器中，**Help / ?** 會開啟內建手冊。手冊語言可設為 Auto (Windows UI)、中文、English 或 中英雙語 / Both；佈景主題選項可在 Night 與 Day 之間切換外掛介面。這些是 [Source/PluginEditor.cpp](Source/PluginEditor.cpp) 的原始碼層行為；留有紀錄的稽核並未在 DAW 中實際操作編輯器。

## 驗證紀錄

驗證紀錄見 [VERIFICATION.md](VERIFICATION.md)（英文原文）與 [VERIFICATION.zh-CN.md](VERIFICATION.zh-CN.md)（簡體中文譯本）；[SOURCE-PARITY.json](SOURCE-PARITY.json) 列出 `Source/` 下九個凍結檔案的 SHA-256，以及每款效果器的兩個 VST3 類別 ID。

| 檢查項目 | 0.4.6 紀錄結果 |
| --- | --- |
| Windows x64 Release 設定與建置 | 五個 VST3 目標全部以 CMake 與 MSVC 19.44 針對 JUCE 9.0.1 建置成功 |
| VST3 身分 | JUCE 的 manifest 輔助工具載入了每個建置出的模組；五款產品名稱、廠商、版本、元件 ID 與控制器 ID 皆與 0.4.6 參考版一致 |
| 字型聲明 | 每個重建的外掛包都包含正確的 Martian Mono OFL 聲明；內嵌字型位元組與凍結紀錄一致 |
| 離線 DSP 測試 | 7/7 個 CTest 目標通過 |
| DAW 與平台檢查 | 僅 Windows x64；DAW 音訊、編輯器、自動化與其他平台不在稽核範圍內 |

稽核紀錄還指出：重建的二進位檔與封存的 0.4.6 二進位檔 SHA-256 不同；編譯出的外掛、原始建置日誌或宿主日誌留在個別的建置目錄中。本原始碼樹不包含這些二進位檔或日誌。

## 限制與未驗證範圍

- **沒有 DAW 測試。** 留有紀錄的稽核完成了外掛建置與 VST3 身分檢查。DAW 中的音訊輸出、編輯器行為、自動化與宿主相容性均未測試；建置成功、類別 ID 相符，並不能說明特定宿主會如何載入或執行這些效果器。
- **僅 Windows x64。** 其他平台、架構與編譯器沒有紀錄結果。這套 CMake 建置方式或許能在其他平台運作，但本儲存庫不宣稱這類相容性。
- **數值測試，不是聽感測試。** 離線測試比較產生的訊號，不評斷音質、專案中的音樂表現，也不評斷這些效果器在真實素材上的聽感。
- **僅立體聲、8–192 kHz。** 處理器只支援立體聲輸入與輸出，並將 8 kHz–192 kHz 之外的取樣率視為不支援；在這些情況下，`processBlock` 會直接返回（乾聲直通）、不做處理。這是原始碼層行為，不是實測的宿主相容矩陣。
- **沒有二進位檔。** 外掛二進位檔、宿主擷取紀錄與音訊素材不在本原始碼版本內。`v0.4.6` 是純原始碼發行版，不附帶編譯好的外掛包或安裝程式。

## 協助與貢獻

建置問題、文件錯誤與可重現的 bug 請回報到 [GitHub Issues](https://github.com/huaidj/huaidj-vst-suite/issues)。請附上平台、編譯器、CMake 與 JUCE 版本、執行的命令以及完整錯誤訊息。請使用合成的測試音訊，並移除日誌中的個人路徑；不要上傳私人錄音、專案檔或憑證。

歡迎透過 Pull Request 提交文件、測試與原始碼修正。請保持改動聚焦，說明執行了哪些命令、得到什麼輸出，並告知是否曾在 VST3 宿主中試過。本儲存庫只有原始碼，請勿附上編譯好的外掛。

## 授權與第三方聲明

HuaiDJ VST3 套件的原始碼採用 [AGPL-3.0-only](LICENSE) 授權。內嵌的 Martian Mono 字型維持在 [SIL Open Font License 1.1](licenses/OFL-MartianMono.txt) 之下。JUCE 9.0.1 是外部相依，依 AGPLv3 使用；原始建置使用 Audio Plugin Coder 1.8.0，其 [MIT 聲明](licenses/APC-MIT.txt) 繼續保留。第三方來源見 [NOTICE.md](NOTICE.md) 與 [JUCE 9.0.1 授權聲明](licenses/JUCE-9.0.1.md)。

© 2026 坏DJ
