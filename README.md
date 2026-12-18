# NFSHP2 LAA Patcher

Gives **Need for Speed: Hot Pursuit 2** (PC, 2002) **4 GB** of memory instead of 2 GB on 64-bit Windows, by setting the *Large Address Aware* flag in `nfshp2.exe`. For players who run many or large mods at once.

*日本語の説明は下にあります ・ 繁體中文說明在下方*

**[Download the latest release](../../releases/latest)** — `NFSHP2-LAA-Patcher-v1.0.0.0.zip`

![The patcher after a double-click in the game folder](images/patcher-en.png)

## What it is

The game is a 32-bit program. By default Windows gives such a program 2 GB of address space, and everything the game and its mods load has to fit in it: tracks, cars, textures, and each mod's own data. When it runs out, the game crashes. A 32-bit program whose header carries the Large Address Aware flag gets 4 GB on 64-bit Windows instead.

This program sets that flag. **One byte of the file changes** — the low byte of `Characteristics` in the PE header, at file offset `0x13E`: `0x0F` → `0x2F`. Nothing else in the file is touched, and the result is checked byte for byte after it is written.

## Do I need it?

- **Weather 0.9.3.0 + Car Slots 1.0.0.0 together: no.** In our test drives with both, a race used at most about 0.9 GB of address space (DXVK package; about 0.65 GB with the other two).
- **Many mods, large mods, converted tracks: yes.** Mods with big assets (more characters, high-resolution textures, tracks converted from other games) can run past 2 GB.
- **It does not fix every crash.** The game also has fixed-size memory pools inside the 2 GB (cars, tracks, characters). Those are a different limit, and the mods enlarge them themselves.
- **64-bit Windows only.** 32-bit Windows gives at most 3 GB, and only with a boot setting.

## Which exe

| `nfshp2.exe` | Size | What the patcher does |
|---|---|---|
| v2.42 No-CD fixed (the one the mods need) | 2,965,504 bytes, MD5 `ff5e1c9ffb508722d61b745edfc77313` | patches it; the result is MD5 `0e20282a66619b71abc8c20a9f8616b9` |
| the same, already patched | MD5 `0e20282a66619b71abc8c20a9f8616b9` | says so and stops |
| the CD version with SafeDisc | 3,715,461 bytes | refuses (SafeDisc checks its own file, and it does not run on Windows 10/11 anyway) |
| anything else | — | refuses, unless you add `--force` |

## How to use

1. Copy `nfshp2-laa-patcher.exe` into the game folder, next to `nfshp2.exe`.
2. Double-click it. It writes **`nfshp2_laa.exe`** next to `nfshp2.exe`. `nfshp2.exe` itself is not changed.
3. From now on start the game with **`nfshp2_laa.exe`** (make a new shortcut if you use one).

If the game is under `C:\Program Files (x86)`, Windows will not let a normal program write there: right-click the patcher and choose **Run as administrator**. (The patcher reports this instead of letting Windows silently put the file somewhere else.)

| Command | |
|---|---|
| `nfshp2-laa-patcher.exe` | write `nfshp2_laa.exe` (default) |
| `nfshp2-laa-patcher.exe --in-place` | change `nfshp2.exe` itself, so your shortcuts keep working; the original is kept as `nfshp2.exe.before-laa` |
| `nfshp2-laa-patcher.exe --restore` | clear the flag again |
| `nfshp2-laa-patcher.exe --check` | only tell what the file is |
| `nfshp2-laa-patcher.exe <path>` | patch an exe somewhere else (you can also drop it on the patcher) |

To undo the default mode, just delete `nfshp2_laa.exe`. The messages appear in English, Japanese or Chinese, following your Windows language.

**`laa-patcher.ps1`** does exactly the same in PowerShell, for anyone who would rather read every line first: put it in the game folder, right-click it, *Run with PowerShell*.

**Is it on?** The mod host writes `memory at start: LAA` into its log (set `Log=1` in `Mod\NFSHP2-host.ini`; the log is `Mod\NFSHP2-mods.log`, or `scripts\NFSHP2-mods.log` with the ASI package).

## How it was tested

- **The patcher:** 31 automatic checks on copies of the real files — the patched exe equals, byte for byte, the LAA exe the mods have been developed with since September 2026; the SafeDisc exe, unknown files, DLLs, a write-protected folder and an exe in use are all refused without leaving anything behind. The PowerShell version passes the same checks.
- **The game above 2 GB:** a patched exe is only really tested once it gets memory above 2 GB, and normally Windows hands that out last. So for the test every free byte below 2 GB was reserved before the game started, which forces everything the game and the mods allocate above 2 GB. With Weather 0.9.3.0 + Car Slots 1.0.0.0, each of the three packages (Standard, DXVK, ASI) drove one lap on each of four tracks on the patched exe: 12 laps, no crash, no error, the pictures normal. (A small test program with the typical bug of a 32-bit program that is not ready for LAA does fail under the same test, so the method finds such bugs.)

## Antivirus

The program is not signed, and some antivirus programs distrust any tool that changes an exe. Compare the SHA-256 on the release page, read `laa-patcher.ps1`, or build the program yourself from [`nfshp2_laa_patcher.cpp`](nfshp2_laa_patcher.cpp) (Visual Studio 2022, `laa-patcher.vcxproj`, Release | Win32; `tests/run_tests.ps1` runs the checks).

---

## 日本語

**Need for Speed: Hot Pursuit 2**（PC 版）が 64 ビット Windows で **4 GB** のメモリを使えるようにします。`nfshp2.exe` の *Large Address Aware* フラグを立てるだけのツールです。MOD をたくさん・大きいものを同時に使う方向けです。

**[最新版をダウンロード](../../releases/latest)**

- ゲームは 32 ビットのプログラムで、通常は 2 GB のアドレス空間しか使えません。足りなくなるとゲームが落ちます。
- 変わるのは **ファイルの 1 バイトだけ**（PE ヘッダの `Characteristics`、オフセット `0x13E`：`0x0F` → `0x2F`）。書き込み後に 1 バイトずつ照合します。
- **Weather 0.9.3.0 + Car Slots 1.0.0.0 の併用には不要**です（テスト走行で使ったアドレス空間は最大約 0.9 GB）。MOD が多い・大きい・変換コースを使うときに必要になります。
- ゲーム内部の固定サイズのメモリプール（車・コース・キャラクター）は別の上限で、これでは直りません。64 ビット Windows 専用です。
- 対象は **nfshp2.exe v2.42 No-CD fixed**（2,965,504 バイト）。SafeDisc 付きの CD 版は対象外、それ以外のファイルは `--force` なしでは変更しません。

**使い方：** `nfshp2-laa-patcher.exe` をゲームフォルダ（`nfshp2.exe` の隣）にコピーしてダブルクリック → **`nfshp2_laa.exe`** が作られます（`nfshp2.exe` は変わりません）。今後は `nfshp2_laa.exe` で起動してください。ゲームが `C:\Program Files (x86)` の下にある場合は「管理者として実行」。`--in-place` で `nfshp2.exe` 自体を変更（元は `nfshp2.exe.before-laa`）、`--restore` で元に戻す、`--check` で確認だけ。`laa-patcher.ps1` は同じ処理の PowerShell 版です。

**テスト：** パッチ済み exe の 2 GB 以上のメモリを強制的に使わせた状態で、Weather + Car Slots の 3 パッケージそれぞれ 4 コース 1 周ずつ（計 12 周）走行し、クラッシュ・エラーなし。

**確認：** フラグが立っていると MOD ホストのログに `memory at start: LAA` と出ます（`Mod\NFSHP2-host.ini` で `Log=1`）。

**ウイルス対策ソフト：** 署名のないプログラムです。リリースページの SHA-256 と照合するか、`laa-patcher.ps1` または [`nfshp2_laa_patcher.cpp`](nfshp2_laa_patcher.cpp) のソースコードをお使いください。

---

## 繁體中文

讓 **Need for Speed: Hot Pursuit 2**（PC 版）在 64 位元 Windows 上使用 **4 GB** 記憶體，而不是 2 GB。做法是在 `nfshp2.exe` 設定 *Large Address Aware* 旗標。給同時使用很多或很大 mod 的玩家。

**[下載最新版](../../releases/latest)**

- 遊戲是 32 位元程式，預設只有 2 GB 位址空間，用完遊戲就會當掉。
- **只改檔案的 1 個位元組**（PE 標頭的 `Characteristics`，偏移 `0x13E`：`0x0F` → `0x2F`），寫入後逐位元組比對。
- **Weather 0.9.3.0 + Car Slots 1.0.0.0 一起用不需要**（測試跑圈時最多只用了約 0.9 GB 位址空間）。mod 多、mod 大、使用轉換賽道時才需要。
- 遊戲內部固定大小的記憶體池（車輛、賽道、角色）是另一種上限，這個工具解決不了。只適用 64 位元 Windows。
- 適用 **nfshp2.exe v2.42 No-CD fixed**（2,965,504 位元組）。有 SafeDisc 的光碟版不處理；其他檔案不加 `--force` 就不修改。

**使用方法：** 把 `nfshp2-laa-patcher.exe` 複製到遊戲資料夾（`nfshp2.exe` 旁邊）後雙擊 → 產生 **`nfshp2_laa.exe`**（`nfshp2.exe` 不變）。之後請用 `nfshp2_laa.exe` 啟動遊戲。遊戲裝在 `C:\Program Files (x86)` 底下時，請「以系統管理員身分執行」。`--in-place` 直接修改 `nfshp2.exe`（原檔保留為 `nfshp2.exe.before-laa`），`--restore` 還原，`--check` 只檢查。`laa-patcher.ps1` 是同樣功能的 PowerShell 版。

**測試：** 強迫遊戲只用 2 GB 以上的記憶體，Weather + Car Slots 三種套件各跑 4 條賽道一圈（共 12 圈），沒有當掉、沒有錯誤。

**確認：** 旗標開啟時，mod host 的 log 會寫 `memory at start: LAA`（把 `Mod\NFSHP2-host.ini` 的 `Log` 改成 1）。

**防毒軟體：** 本程式沒有數位簽章。請對照發佈頁的 SHA-256，或改用 `laa-patcher.ps1`、[`nfshp2_laa_patcher.cpp`](nfshp2_laa_patcher.cpp) 的原始碼。
