# v3.2.4 OLED 候選版

上下兩排各五個方格改為 12 × 12 px，同排格間留白維持 3 px。每排寬 72 px，在 79 px 中央區近似置中，左留白 3 px、右留白 4 px。上排 y=3–14、下排 y=51–62，避開中央大字和 BPM 標籤。左右資訊欄不動；三位數 Clock 小字的字元之間恢復 1 px 留白。

`midi_debug`、`midi_dfu` 建置成功，44 項測試全數通過，含方格像素範圍、格距、填色與小字 BPM。舊 DFU 和原廠備份未變動。

已刷入踏板，50,336 位元組逐一讀回一致，原廠 bootloader 未變動。實體 OLED 畫面尚未驗證。

正常開機後，用 Mac Editor 的 CoreMIDI 連線程式實測 `HELLO` 與兩次 `READ`；每次 12 個分塊、共 184 bytes，結果一致。未寫入設定，未驗證實機儲存、重開保留或拔插 USB 後的重連。

- DFU：`artifacts/candidates/v3.2.4/uli-midi-mod-v3.2.4-oled-test.dfu`
- DFU SHA-256：`5dbac4141012f66fbd53a68cac9373a650904237b4f6d062bd7fa0c0c442a44e`
- 50,336-byte payload SHA-256：`7385391cd2fa7510b1d3d8b67a334239472ea5a0c6663432d5e919f6f6002d2c`
