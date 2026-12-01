# v3.1.0 設定協議（USB MIDI SysEx，協議版本 1）

僅正常開機使用 USB MIDI，不啟用 DFU、不寫 MCU Flash。Editor 一次只送一個請求，收到相同序號的回覆再送下一筆。以下皆為十六進位（除非有單位或另外註明）。

- 請求：`F0 7D 55 4C 49 01 CMD SEQ [BODY] F7`。`7D` 是非商業用 SysEx ID；`55 4C 49` 是 uLi 命名空間。`SEQ` 為 7-bit 序號。
- 回覆：相同表頭，`CMD | 40`，原序號，接 `RESULT`、回覆 body、`F7`。結果 `00` 成功、`01` 格式／值無效、`02` 交易缺漏或狀態已過期、`03` 設定尚在寫入、`04` EEPROM 離線。
- 資料一共 **184 bytes**，兩組 profile 各 92 bytes：EXP1 CC、EXP2 CC、10 個 key（順序 `1 2 3 4 5 6 7 8 9 0`）。每鍵 9 bytes：`mode, number, toggle, channel, hold_mode, hold_number, hold_toggle, hold_channel, hold_time`。
- `mode` 0=CC、1=PC、2=Clock；`hold_mode` 0=停用、1=CC、2=PC；`hold_time` 0=500 ms、1=1,000 ms、2=2,000 ms。Channel 線上是 0–15，畫面顯示 1–16。CC 才有 Toggle。每塊 16 bytes，最後一塊 8 bytes。

| CMD | 請求 body | 成功回覆 body（不含 RESULT） |
| --- | --- | --- |
| `01` HELLO | 無 | `03 01 00 0C`（韌體 3.1.0，12 塊） |
| `02` READ | 塊號 `00`–`0B` | 塊號 + 資料。從 0 開始拍快照，期間如有修改，下一塊回報過期。 |
| `03` BEGIN | 無 | 無，開始暫存新交易。 |
| `04` WRITE | 塊號 + 資料 | 無，未提交、不改踏板參數。 |
| `05` COMMIT | 無 | 無：已驗證且放入 RAM，**不代表已寫入 EEPROM**。 |
| `06` STATUS | 無 | 保存狀態：`00` 離線、`01` 就緒、`02` 等待、`03` 已保存、`04` 錯誤；第二 byte 是錯誤碼。 |
| `07` ABORT | 無 | 無，只取消未提交的暫存寫入。 |

Editor 確認裝置與版本後才允許寫入。依序 BEGIN、WRITE 全部塊、COMMIT、輪詢 STATUS 到已保存、重讀全部資料比對，才能顯示保存成功。如 COMMIT 的回覆遺失，狀態不確定，不自動對舊裝置重送，應重讀。讀／寫裝置端暫存會因 USB class 重設、間隔 10 秒或本機設定修改而失效。設定操作在主迴圈執行，USB IRQ 只收一筆 request，並保留 MIDI realtime pass-through。
