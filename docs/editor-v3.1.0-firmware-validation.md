# v3.1.0 候選韌體驗證

這是開發測試版，已寫入實體踏板並逐位元組讀回驗證；`v3.0.2` 候選檔與既有穩定版檔案未覆蓋。

- 韌體候選檔：`artifacts/candidates/v3.1.0/uli-midi-mod-v3.1.0-test.dfu`；開機顯示 `uLi MIDI Mod v3.1.0`。
- DFU SHA-256：`ed9bc7f4186207cbbfd1cf7c66b6ad0424856777b169ce145cf1165d7a0e4462`。
- 應用程式 payload 50,172 bytes，SHA-256：`d86fced8e57ce017674c6e46bb283e6c18e5e3e6dcca10bce0d78c289ac05603`。單一 target/element、`0x08003000`、向量、payload、CRC、Flash 保護邊界已核對。
- `midi_debug` 與 `midi_dfu` 均在隔離目錄 clean build；完整主機測試 42 項通過。按鍵測試涵蓋去彈跳、Press、Tap/Hold 邊界、並行、放開不重發、時鐘回捲；EEPROM 測試執行實際 C 保存程式、以 24C08 測試替身驗證遷移、失敗／中斷、重啟和舊槽保留；協議測試涵蓋分塊提交、過期、原始設定修改和保存狀態。原始紀錄只留在本機。
- 原廠 EEPROM 區與舊版 `0x080`、`0x100` 雙槽不寫入；新版用 `0x180`、`0x280` 雙槽。升級讀入既有設定，長按預設關閉；降回 `v3.0.2` 時使用舊槽，不會看到 v3.1 開始後的新版編輯。
- 實體刷機：先讀回確認原本的 `v3.0.2`，寫入後比對 `v3.1.0` 的 50,172 bytes 全數一致，且原廠 bootloader 的 0x3000 bytes 與寫入前一致。
- 尚未驗證：正常開機畫面、實體 EEPROM 遷移／寫入、Mac CoreMIDI 與踏板連線、實際 Press/Tap/Hold USB/DIN 訊號與延遲。USB 連線測試需正常開機進演奏模式，不在 DFU 內執行 Editor 寫入。
