# MeloAudio MIDI Commander — uLi MIDI Mod v3

> MeloAudio MIDI Commander 自訂韌體與 macOS 設定編輯器。支援 USB／DIN MIDI、兩組 CUS 設定檔及兩支 Expression 踏板。

V3 以上游 custom firmware commit `c03e265` 為基準。最新測試候選版是 `v3.2.4`，可沿用既有 Mac Editor；目前的穩定版仍是 `v3.0.1-stable`。

## 下載

| 版本 | 韌體 | Mac Editor |
| --- | --- | --- |
| `v3.2.4` 最新測試候選版 | [下載 DFU](artifacts/candidates/v3.2.4/uli-midi-mod-v3.2.4-oled-test.dfu?raw=true) | [下載 ZIP（Apple Silicon，macOS 13+）](artifacts/candidates/v3.1.0/MIDICommanderULIEditor-v3.1.0-macos-arm64.zip?raw=true) |
| `v3.1.0` 測試候選版 | [下載 DFU](artifacts/candidates/v3.1.0/uli-midi-mod-v3.1.0-test.dfu?raw=true) | 同上 |
| `v3.0.2` 修正候選版 | [下載 DFU](artifacts/candidates/v3.0.2/uli-midi-mod-v3.0.2-test.dfu?raw=true) | 不支援 |
| `v3.0.1-stable` | [下載 DFU](artifacts/releases/uli-midi-mod-v3.0.1-stable.dfu?raw=true) | 不支援 |

`v3.1.0` 加入 Mac Editor、每鍵 MIDI 通道與短踩／長按。`v3.0.2` 包含 USB 啟動、誤入充電模式和踏鍵 LED 的修正；這些修正也包含在 `v3.1.0`。

`v3.2.4` 加入 OLED 上下兩排 12 × 12 像素的踏鍵狀態格與 Clock BPM 顯示，移除中央大框。格距為 3 像素，兩側資訊欄保留。見[驗證紀錄](docs/oled-v3.2.4-validation.md)。

<p align="center">
  <img src="docs/images/meloaudio-midi-commander.jpg" alt="MeloAudio MIDI Commander MIDI 腳踏控制器" width="640">
</p>

<p align="center"><sub>MeloAudio MIDI Commander USB／DIN MIDI 腳踏控制器</sub></p>

## 硬體概覽

MeloAudio MIDI Commander 是一台可用腳操作的 MIDI 控制器：十顆腳踏開關用來送出 MIDI 指令，中央螢幕用於顯示目前模式與設定。它可透過 USB 或 DIN MIDI 連接電腦、效果器、音訊介面與其他可接收 MIDI 的設備，並提供兩個 expression pedal 輸入，可控制音量、wah 或其他連續參數。

本專案的 V3 韌體適用於此硬體平台，提供 CUS1／CUS2 兩組各十鍵的可設定控制、USB 與 DIN MIDI 輸出，以及電池與充電模式支援。產品圖來源：[Rockin' Online Store](https://en.rockin.co.jp/shop/archives/115745.html)。

## 穩定版

- 版本：`v3.0.1-stable`
- 開機顯示：`uLi MIDI Mod v3`
- DFU：[uli-midi-mod-v3.0.1-stable.dfu](artifacts/releases/uli-midi-mod-v3.0.1-stable.dfu)
- DFU SHA-256：`f1eb0bc1261bca12a183bbf1994ab5c135c1434d685fc99785dd6ab4b4b96a92`
- 韌體 payload SHA-256：`169157eefe9164c86e0bf296b2a70d426e2634a2516e8ebdda04905d5e6ee6b9`
- 完整檢查紀錄：[STABLE-v3.0.1.md](docs/STABLE-v3.0.1.md)

這個 DFU 已於 2026-08-14 刷入實機，並確認電池模式顯示 `2.61V / 100%`。DFU 只包含從 `0x08003000` 開始的應用程式，不覆蓋原廠 bootloader。上一版 `v3.0.0-stable` 仍保留在 releases 目錄作為回復點。

## 用 Mac Editor 設定踏板

1. 先[刷入候選 DFU](#安全燒錄與救援)，再正常重開機。使用 `v3.2.4` 時，開機畫面應顯示 `uLi MIDI Mod v3.2.4`。
2. 解壓縮 Editor ZIP，打開 `MIDICommanderULIEditor.app`。讓踏板以 USB 連到 Mac，在 Editor 選「重新掃描」→ 選擇踏板 →「連線並讀取」。不要在 DFU 模式連 Editor。
3. 選 CUS1 或 CUS2，再選踏鍵或 Expression。踏鍵可設 PC、CC、MIDI 通道與 CC Toggle，主要動作也可選 MIDI Clock。改完按「保存至裝置」，等畫面顯示「已保存」再拔線。

| 每鍵模式 | 踏板何時發送 |
| --- | --- |
| 長按關閉（Press） | 踩下即送 A，放開不送。適合 Looper 或 Tap Tempo。 |
| 短踩／長按（Tap / Hold） | 門檻前放開只送 A；按到門檻只送 B 一次，放開不再送 A。門檻可設 500 ms、1 秒、2 秒。 |

長短按由踏板判斷。保存後不用開著 Editor，可用 DIN MIDI 演奏，或把 USB 接到其他 MIDI Host。`v3.2.4` 已刷入並逐位元組讀回一致；現有 Editor 的連線程式已通過實機握手和設定讀取。實機儲存、重開保留與拔插 USB 後重連未測。見 [Editor 說明](editor/README.md)。

## 版號規則

- 版號格式 `MAJOR.MINOR.PATCH`：重大更新加第一碼、新增小功能加第二碼、只修 bug 加第三碼。進位時右邊的碼歸零。
- 每次調整版號都同步更新開機畫面及 DFU 檔名，刷機後可從面板辨識實際啟動的韌體。

## 操作

- 正常開機：CUS1
- 按住 `9` 開機：CUS2
- 按住 `0` 開機：設定模式
- 按住 `5` 開機：充電模式

實體按鍵固定為：

```text
1 2 3 4 5
6 7 8 9 0
```

設定模式：`2` 選 CUS1、`3` 選 CUS2、`5` 上移、`0` 下移、`7` 減、`8` 加。修改後約 300 ms 自動保存；畫面顯示 `WAIT`、`SAVED` 或 `E碼`。

每顆鍵的主要動作可設定 CC、PC 或 MIDI Clock。CC 的 TAG／Toggle 關閉時，每次觸發送 127；開啟時，每次觸發交替送 127／0。觸發時機依上面的 Press 或 Tap / Hold 模式決定。

## 主要功能

- CUS1、CUS2 各有十顆可設定按鍵。
- USB MIDI 與 DIN MIDI 輸出。
- USB Host 傳入的 MIDI realtime Clock、Start、Continue、Stop 轉送到 DIN MIDI。
- 兩組 expression pedal 輸入。
- 正常 UI 顯示 CUS、按鍵、MIDI 訊息與 expression meter。
- USB 連線時左上只顯示 `USB`；拔除後切回小型 `BAT`、電量百分比與電壓。
- USB 使用後拔線，電池／DIN 模式繼續運作，不會因 USB suspend 讓整台停住。
- watchdog 與 warm-reset crash telemetry；fault handler 不擦寫 Flash。

電池百分比是兩顆 NiMH AAA 在機器帶載時的電壓估計，不是充電器容量計。V3.0.1 依實機外部充滿後讀到的 `2.57V` 校正：`2.55V` 以上顯示 100%，`2.00V` 以下顯示 0%。

## 設定保存

V3 不把設定寫進 MCU 程式 Flash，也不使用舊版 CSV／GUI raw Flash 寫入流程。

- 設定保存在原廠 24C08 外部 EEPROM。
- 保留原廠 `0x000–0x07F`。`v3.0.x` 使用 `0x080`／`0x100`；`v3.1.0` 使用獨立的 `0x180`／`0x280`，首次升級讀入舊設定，長按預設關閉。退回 `v3.0.2` 時仍讀舊雙槽，`v3.1.0` 的新編輯不會帶回舊版。
- CUS1、CUS2 一起保存，含 generation、CRC32、掉電安全提交及寫後讀回。
- 保存失敗時不丟棄尚未保存的變更，會退避後重試。

請不要使用舊版 `CSV_to_Flash.py` 或 GUI 對 V3 寫入設定。

## 充電模式

充電模式沿用由原廠完整韌體交叉還原的腳位與判斷：PC10 active-low open-drain 控制、PC0 充電狀態、PA1 USB sense、PC5 電池 sense。安全路徑包含 USB 電壓門檻、低電池拒絕、不可充電電池判斷及 12 小時硬逾時；任何完成或錯誤狀態都先關閉 PC10。

目前已實機確認能進入充電、顯示穩定電壓與持續進度；「實際充滿後由 PC0 自動停止並顯示完成」尚未完成一次從低電量到滿電的長時間實機驗證。第一次完整充電仍應有人在場觀察，勿把未驗證項目當成保證。

## 安全燒錄與救援

日常使用建議選穩定版；要試用 Mac Editor 或新的 OLED 顯示，請選上方 `v3.2.4` 候選 DFU。可從開機畫面辨識刷入的版本。

**進入 DFU：**踏板關機、USB 接上電腦，同時按住右下角兩鍵 `9` 和 `0` 再開機。螢幕全黑、3 號 LED 亮起時可放開。用 DFU 工具選 `Internal Flash`（alt 0）寫入下載好的 `.dfu`。寫完再不按鍵重開機；之後用 Editor 改設定不需要再進 DFU。

專案的安全上傳腳本會檢查：

- 原廠 512 KB 救援備份的固定 SHA-256。
- stack pointer 與 reset vector 必須落在合法範圍。
- DFU 只能有一個 target／element，起點必須是 `0x08003000`。
- payload、DfuSe CRC 與內部 Flash 保護邊界必須一致。
- 必須只找到一個 STM32 DFU alt 0 裝置。

從目前原始碼建置及安全上傳（上傳的是此次建置結果，不是上方下載的穩定版檔案）：

```bash
python3 -m platformio run -e midi_dfu
python3 -m platformio run -e midi_dfu -t upload
```

DFU 模式仍由原廠 bootloader 提供，所以應用程式故障時仍可重新刷入。完整原廠 Flash 備份保存在 `backup/dumped_firmware.bin`，SHA-256 為 `c296af705132ce3997c896552281c66ac522df7a158ee198a0d6a1283a9d755f`。

## 開發驗證

```bash
python3 -m unittest discover -s python -p 'test_*.py' -v
python3 -m platformio run -e midi_debug
python3 -m platformio run -e midi_dfu
```

詳細功能邊界見 [V3 scope](docs/v3-scope.md)，充電逆向證據見 [factory-charge-reverse.md](docs/factory-charge-reverse.md)。

## 來源

本專案延續 `midi-commander-custom` 的 STM32、USB MIDI、DIN MIDI、OLED 與 expression pedal 基礎。原廠 binary 只用於行為比對與救援，不把不可維護的 binary 當原始碼直接修改。
