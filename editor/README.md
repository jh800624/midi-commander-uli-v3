# MIDI Commander ULI Editor

macOS 13+ SwiftUI/CoreMIDI 編輯器，使用 v3.1 SysEx 設定協議；不包含韌體、燒錄或安裝流程。Apple Silicon 測試版可沿用在 `v3.2.4`。已用 Editor 的連線程式實測握手與讀取；未寫入實機設定。

## 使用測試版

1. 從 [候選檔](../artifacts/candidates/v3.1.0/MIDICommanderULIEditor-v3.1.0-macos-arm64.zip) 解壓縮，開啟 `MIDICommanderULIEditor.app`。這是本機簽署的測試版，未做 Apple 公證。
2. 踏板需先刷入支援 Editor 的 `v3.2.4` 或 `v3.1.0`，再正常開機進 CUS1 或 CUS2。用 USB 接 Mac，在 Editor 點「重新掃描」，選擇裝置並點「連線並讀取」。不要在 DFU 模式使用 Editor。
3. 選 CUS1／CUS2 和踏鍵，修改 A/B，再按「保存至裝置」。B 關閉時踩下即送 A；B 開啟時，未達門檻放開送 A、按到門檻只送 B。

## 本機建置、測試與封裝

```sh
cd editor
./build-local.sh
open dist/MIDICommanderULIEditor.app
```

腳本會執行 `swift test`、release build，建立 `dist/MIDICommanderULIEditor.app` 與 `dist/MIDICommanderULIEditor-macos.zip`。它不會安裝 app，也不會寫入任何 MIDI 裝置。

## 連線與安全寫入

1. 候選端點必須具有既有 ULI 名稱，或 CoreMIDI 可觀察到 `MIDI Commander Custom` 產品與 `MIDI Commander` 製造者描述；找不到或來源配對有歧義時不會連線。
2. Editor 只接受與 destination 相同 entity/device 的唯一 source，先送 `HELLO`，且回覆必須為 `[3, 1, 0, 12]`。HELLO 未確認前讀取與保存都被封鎖。
3. 選擇另一個裝置會使既有連線失效。連線、讀取或保存期間 UI 會鎖定，避免舊 service 或重疊工作寫入。
4. 保存依序為 BEGIN、12 個 WRITE、COMMIT、STATUS 輪詢。COMMIT 只代表 RAM 接受；只有 `saved` 且重新 READ 的完整 184 bytes 與本地快照完全相同，畫面才顯示「已保存」。任何逾時、非預期序號／命令、離線、錯誤或讀回不同都顯示失敗。

資料模型固定為兩個 profile，每個 profile `[EXP1, EXP2] + 10×9`，共 184 bytes、每塊 16 bytes（最後一塊 8 bytes）；所有資料皆 7-bit。踏鍵選擇器依實體順序顯示兩列：`1 2 3 4 5`／`6 7 8 9 0`。A 可為 CC/PC/Clock；B 僅 disabled/CC/PC；Toggle 只會在 CC UI 顯示，通道畫面顯示 MIDI 1–16（封包為 0–15）。

## 離線使用

尚未提供檔案匯入／匯出；可以在未連線時修改 UI，但無法送出設定。測試不會建立 CoreMIDI transport 或傳送任何實體 MIDI 訊息。
