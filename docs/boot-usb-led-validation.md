# V3 USB／充電開機／踏板 LED 修正驗證

未刷機。`artifacts/releases/` 仍是既有穩定版本；這次建出的 DFU 是待實機驗證的候選檔。

## 來源與備份

工作目錄為 `版本/v3`，`platformio.ini` 的 `src_dir` 是 `firmware`。工作目錄及韌體子目錄無 Git，不能判斷提交狀態，也不能保證舊備份涵蓋變更。與 `backups/2026-08-14/v3.0.1` 的可比檔案中，README、scope、`battery.c` 與安全測試已有差異。本次以現存工作樹為基準，修改前複製 165 個檔案到 `backups/2026-12-01/v3-firmware-fixes-before/`，並逐檔驗證雜湊。該處的 `SHA256-before.json` 也記錄既有原廠備份、舊備份及產物，修改後確認 45 個檔案雜湊無變化。

## 分項結果

| 問題 | 原始碼證據與本次修正 |
|---|---|
| USB 先接時按鍵無反應 | 原程式在應用初始化前啟動 PCD，但 PC12 到啟動畫面後才接通板上 USB 上拉。原 suspend 回呼清除傳送佇列，resume 回呼在 USB IRQ 內操作共用 OLED/I²C 和 LED，重複 suspend 還能覆蓋原狀態。現在先初始化本機狀態，再啟動 PCD 並由 HAL hook 接通上拉；suspend 保留既有 USB 傳送狀態，不影響 DIN；真正 reset/disconnect 才清理 MIDI 端點與舊佇列。改動 `main.c`、`usbd_conf.c`、`usbd_midi.c`。 |
| 偶發開機進充電模式 | 舊程式只讀一次 active-low 的 PB10，短低脈衝就能選中。現在等 GPIO 上拉穩定，再在至少 30 ms 的取樣窗口持續讀到低才進充電。`charge_diagnostic.c`、PC10 控制、USB／電池門檻不變。改動 `main.c`。 |
| Expression 與 LED | Expression 更新 MIDI CC 和 OLED meter，並未直接改 toggle；但舊下拉實作用整埠 ODR 讀改寫，可能在 IRQ 改寫共用埠 LED 時覆蓋輸出。原 TAG OFF／PC／Clock LED 另外採瞬時顯示。現在 expression 只原子清自己的 pin，USB IRQ 不寫 LED；十鍵在演奏模式各自鎖存亮滅，放開不變、不送 MIDI，TAG 設定仍只決定 CC 數值。改動 `expression.c`、`switch_router.c`、`main.c`、`usbd_conf.c`。 |

上述是已定位的程式缺陷；缺少現場 USB、GPIO 波形或實機資料，不能斷言每次偶發症狀都是同一原因。

## 已通過

- `python/test_boot_usb_led_regressions.py`：同一組 6 項回歸對修改前來源全失敗，修正後全通過。測試包含主機端 C stub 與原始碼檢查，未模擬 STM32 USB 電氣層。
- 更新 `python/test_firmware_safety.py`，保留充電保護與 DIN 不受 USB suspend 影響的檢查。隔離環境安裝原測試所需 `pandas`，整套 `unittest` 36 項通過，無跳過。
- PlatformIO `midi_debug`、`midi_dfu` 於隔離工作目錄 clean build 成功。候選 DFU 通過單一 target／element、應用起點 `0x08003000`、向量、Flash 保護邊界、payload 比對及 DfuSe CRC 驗證。
- 本紀錄對應尚未編號的本機測試產物（SHA-256：`9635254cb783d806767bb49fcee17bfc01f8dc10fbc5568ca58e1acd1776ab6e`）。同一組修正後來增加開機版本顯示並重新建置為 [`v3.0.2` 候選檔](../artifacts/candidates/v3.0.2/uli-midi-mod-v3.0.2-test.dfu)。

## 待實機驗證

1. USB 預插後重複冷開機，比對電腦和原本使用的 USB host；確認主機完成枚舉後第一個 CC／PC／Clock 事件，同時用 DIN 或本機 LED 區分按鍵掃描與 USB 輸出。再測 host 睡眠喚醒、不拔線續傳、拔除 USB 後 DIN 續用及插回後重新枚舉。枚舉完成前不保證 USB 傳送，韌體不會補送這段時間的按鍵。
2. 有／無 USB 下重複冷開機：無按鍵進 CUS1、短按或放開 5 不誤入、按住 5 進充電，並確認按住 9／0 的既有手勢。充電硬體未測，包含拔線後停充與充滿自動停止。
3. 在 CUS1／CUS2 切換不同鍵的 LED，掃動 EXP1／EXP2 全行程，確認只有 OLED meter、expression MIDI CC 變動；也確認 TAG ON／OFF、PC、Clock 的 MIDI 行為不變。
