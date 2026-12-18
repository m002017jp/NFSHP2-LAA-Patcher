// NFSHP2 LAA Patcher -- sets IMAGE_FILE_LARGE_ADDRESS_AWARE (0x0020) in nfshp2.exe's PE header, so the 32-bit game
// gets a 4 GB address space on 64-bit Windows instead of 2 GB.  One byte changes: the low byte of FileHeader.Characteristics
// (file offset 0x13E in v2.42, 0x0F -> 0x2F).  The PE checksum of v2.42 is 0, so nothing else needs updating.
//
// What it refuses:
//   * the SafeDisc CD build (sections stxt774 / stxt371): its loader checks itself, and it does not run on Windows 10/11;
//   * a file it does not recognise, unless --force (and never a non-i386 or SafeDisc image);
//   * overwriting a different nfshp2_laa.exe, or a backup that is not the original, unless --force.
// Writes go to a temporary file in the same folder and are moved into place, then read back and checked.
//
// Default mode writes a copy (nfshp2_laa.exe) and leaves nfshp2.exe untouched.  --in-place keeps nfshp2.exe.before-laa.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "shell32.lib")

#define PATCHER_VERSION L"1.0.0.0"

namespace {

// ---- messages: English, Japanese, Traditional Chinese -------------------------------------------------------------------

enum Lang { kEn, kJa, kZh };
Lang g_lang = kEn;

enum Msg {
    M_TITLE, M_USAGE, M_FILE, M_KNOWN, M_UNKNOWN, M_ALREADY_LAA, M_NOT_LAA, M_SAFEDISC, M_NOT_PE, M_NOT_FOUND, M_READ_FAILED,
    M_NEED_FORCE, M_WROTE_COPY, M_COPY_EXISTS_SAME, M_COPY_EXISTS_OTHER, M_WROTE_INPLACE, M_BACKUP, M_BACKUP_OTHER,
    M_RESTORED, M_NOTHING_TO_RESTORE, M_WRITE_FAILED, M_ACCESS_DENIED, M_IN_USE, M_VERIFY_FAILED, M_NEXT_COPY, M_NEXT_INPLACE,
    M_PRESS_ENTER, M_BAD_OPTION, M_RESTORE_UNKNOWN, M_COUNT
};

const wchar_t *const kText[M_COUNT][3] = {
    // M_TITLE
    {L"NFSHP2 LAA Patcher " PATCHER_VERSION L" -- 4 GB address space for Need for Speed: Hot Pursuit 2 (PC)\n",
     L"NFSHP2 LAA Patcher " PATCHER_VERSION L" -- Need for Speed: Hot Pursuit 2 (PC) を 4 GB のアドレス空間で動かす\n",
     L"NFSHP2 LAA Patcher " PATCHER_VERSION L" -- 讓 Need for Speed: Hot Pursuit 2 (PC) 使用 4 GB 位址空間\n"},
    // M_USAGE
    {L"Usage: drop nfshp2.exe on this program, or put it in the game folder and double-click it.\n"
     L"  nfshp2-laa-patcher.exe [options] [path\\to\\nfshp2.exe]\n"
     L"  (default)   write nfshp2_laa.exe next to nfshp2.exe; nfshp2.exe is not changed\n"
     L"  --in-place  change nfshp2.exe itself; the original is kept as nfshp2.exe.before-laa\n"
     L"  --restore   clear the flag again (undo --in-place)\n"
     L"  --check     only tell what the file is\n"
     L"  --force     also patch a file this program does not recognise, or overwrite a different file\n"
     L"  --yes       do not wait for Enter at the end\n"
     L"  --lang en|ja|zh\n",
     L"使い方：nfshp2.exe をこのプログラムにドロップするか、ゲームフォルダに置いてダブルクリックします。\n"
     L"  nfshp2-laa-patcher.exe [オプション] [nfshp2.exe のパス]\n"
     L"  （既定）    nfshp2.exe の隣に nfshp2_laa.exe を作る。nfshp2.exe は変更しない\n"
     L"  --in-place  nfshp2.exe 自体を書き換える。元のファイルは nfshp2.exe.before-laa に残す\n"
     L"  --restore   フラグを元に戻す（--in-place の取り消し）\n"
     L"  --check     ファイルの状態を表示するだけ\n"
     L"  --force     認識できないファイルにも適用する／異なるファイルを上書きする\n"
     L"  --yes       最後に Enter を待たない\n"
     L"  --lang en|ja|zh\n",
     L"用法：把 nfshp2.exe 拖到本程式上，或把本程式放進遊戲資料夾後雙擊。\n"
     L"  nfshp2-laa-patcher.exe [選項] [nfshp2.exe 的路徑]\n"
     L"  （預設）    在 nfshp2.exe 旁邊產生 nfshp2_laa.exe；nfshp2.exe 不變\n"
     L"  --in-place  直接修改 nfshp2.exe；原檔保留為 nfshp2.exe.before-laa\n"
     L"  --restore   把旗標改回去（還原 --in-place）\n"
     L"  --check     只顯示檔案狀態\n"
     L"  --force     不認得的檔案也照改／覆寫內容不同的檔案\n"
     L"  --yes       結束時不等 Enter\n"
     L"  --lang en|ja|zh\n"},
    // M_FILE  (%ls path, %lu size, %ls md5)
    {L"File:  %ls\n       %lu bytes, MD5 %ls\n", L"ファイル：%ls\n          %lu バイト、MD5 %ls\n", L"檔案：%ls\n      %lu 位元組，MD5 %ls\n"},
    // M_KNOWN (%ls description)
    {L"Known: %ls\n", L"識別：%ls\n", L"辨識：%ls\n"},
    // M_UNKNOWN
    {L"This file is not one this program knows. It looks like a 32-bit Windows program, but it may be a different version\n"
     L"or a modified exe. Nothing was changed. To patch it anyway, run again with --force (a copy is written; keep a backup).\n",
     L"このプログラムが知らないファイルです。32 ビット Windows プログラムのようですが、別のバージョンか改変された exe の\n"
     L"可能性があります。何も変更していません。それでも適用するには --force を付けて再実行してください（コピーを作ります）。\n",
     L"這不是本程式認得的檔案。它看起來是 32 位元 Windows 程式，但可能是別的版本或改過的 exe。\n"
     L"沒有做任何修改。若仍要修改，請加上 --force 重新執行（會產生副本；請自行備份）。\n"},
    // M_ALREADY_LAA
    {L"State: LAA flag is ON (4 GB address space).\n", L"状態：LAA フラグは ON（4 GB アドレス空間）。\n", L"狀態：LAA 旗標已開啟（4 GB 位址空間）。\n"},
    // M_NOT_LAA
    {L"State: LAA flag is OFF (2 GB address space).\n", L"状態：LAA フラグは OFF（2 GB アドレス空間）。\n", L"狀態：LAA 旗標未開啟（2 GB 位址空間）。\n"},
    // M_SAFEDISC
    {L"This is the SafeDisc-protected CD version of nfshp2.exe. It is not patched: SafeDisc checks its own file, and it\n"
     L"does not run on Windows 10/11 anyway. The mods need the v2.42 nfshp2.exe without SafeDisc. Nothing was changed.\n",
     L"これは SafeDisc で保護された CD 版の nfshp2.exe です。適用しません：SafeDisc は自分自身のファイルを検査し、\n"
     L"Windows 10/11 ではそもそも動きません。mod には SafeDisc のない v2.42 の nfshp2.exe が必要です。何も変更していません。\n",
     L"這是有 SafeDisc 保護的光碟版 nfshp2.exe，不修改：SafeDisc 會檢查自己的檔案，而且在 Windows 10/11 上本來就無法執行。\n"
     L"mod 需要沒有 SafeDisc 的 v2.42 nfshp2.exe。沒有做任何修改。\n"},
    // M_NOT_PE
    {L"This is not a 32-bit Windows program (or the file is damaged). Nothing was changed.\n",
     L"32 ビット Windows プログラムではありません（またはファイルが壊れています）。何も変更していません。\n",
     L"這不是 32 位元 Windows 程式（或檔案已損壞）。沒有做任何修改。\n"},
    // M_NOT_FOUND (%ls)
    {L"nfshp2.exe was not found: %ls\nPut this program in the game folder, or drop nfshp2.exe on it.\n",
     L"nfshp2.exe が見つかりません：%ls\nこのプログラムをゲームフォルダに置くか、nfshp2.exe をドロップしてください。\n",
     L"找不到 nfshp2.exe：%ls\n請把本程式放進遊戲資料夾，或把 nfshp2.exe 拖到本程式上。\n"},
    // M_READ_FAILED (%ls, %lu)
    {L"Could not read %ls (Windows error %lu).\n", L"%ls を読めません（Windows エラー %lu）。\n", L"無法讀取 %ls（Windows 錯誤 %lu）。\n"},
    // M_NEED_FORCE
    {L"Run again with --force to do it anyway.\n", L"それでも行うには --force を付けて再実行してください。\n", L"若仍要執行，請加上 --force 重新執行。\n"},
    // M_WROTE_COPY (%ls target, %ls source file name)
    {L"Done: wrote %ls (LAA on, checked after writing). %ls was not changed.\n",
     L"完了：%ls を作成しました（LAA ON、書き込み後に検証済み）。%ls は変更していません。\n",
     L"完成：已產生 %ls（LAA 開啟，寫入後已驗證）。%ls 沒有變更。\n"},
    // M_COPY_EXISTS_SAME (%ls)
    {L"%ls is already there and is exactly the patched file. Nothing to do.\n",
     L"%ls はすでにあり、適用済みのファイルと完全に一致します。何もしません。\n",
     L"%ls 已經存在，且與修改後的檔案完全相同。不需要動作。\n"},
    // M_COPY_EXISTS_OTHER (%ls)
    {L"%ls is already there but is a different file. It was not overwritten.\n",
     L"%ls はすでにありますが、内容が異なります。上書きしていません。\n",
     L"%ls 已經存在，但內容不同。沒有覆寫。\n"},
    // M_WROTE_INPLACE (%ls)
    {L"Done: %ls now has the LAA flag (checked after writing).\n", L"完了：%ls に LAA フラグを設定しました（書き込み後に検証済み）。\n",
     L"完成：%ls 已設定 LAA 旗標（寫入後已驗證）。\n"},
    // M_BACKUP (%ls)
    {L"Backup of the original: %ls\n", L"元のファイルのバックアップ：%ls\n", L"原檔備份：%ls\n"},
    // M_BACKUP_OTHER (%ls)
    {L"%ls already exists and is not this file without the flag. It was not overwritten.\n",
     L"%ls はすでにあり、このファイルの元の状態と一致しません。上書きしていません。\n",
     L"%ls 已經存在，但不是這個檔案的原始狀態。沒有覆寫。\n"},
    // M_RESTORED (%ls)
    {L"Done: the LAA flag of %ls is off again (checked after writing).\n", L"完了：%ls の LAA フラグを元に戻しました（書き込み後に検証済み）。\n",
     L"完成：%ls 的 LAA 旗標已改回關閉（寫入後已驗證）。\n"},
    // M_NOTHING_TO_RESTORE
    {L"The LAA flag is already off. Nothing to do.\n", L"LAA フラグはすでに OFF です。何もしません。\n", L"LAA 旗標本來就是關閉的。不需要動作。\n"},
    // M_WRITE_FAILED (%ls, %lu)
    {L"Could not write %ls (Windows error %lu). Nothing was changed.\n", L"%ls に書き込めません（Windows エラー %lu）。何も変更していません。\n",
     L"無法寫入 %ls（Windows 錯誤 %lu）。沒有做任何修改。\n"},
    // M_ACCESS_DENIED
    {L"Windows refused to write in this folder. If the game is under \"Program Files\", right-click this program and choose\n"
     L"\"Run as administrator\".\n",
     L"Windows がこのフォルダへの書き込みを拒否しました。ゲームが「Program Files」の下にある場合は、このプログラムを右クリックして\n"
     L"「管理者として実行」を選んでください。\n",
     L"Windows 拒絕寫入這個資料夾。如果遊戲裝在「Program Files」底下，請在本程式上按右鍵，選「以系統管理員身分執行」。\n"},
    // M_IN_USE
    {L"The file is in use. Close the game and try again.\n", L"ファイルが使用中です。ゲームを終了してから再実行してください。\n",
     L"檔案正在使用中。請先關閉遊戲再執行。\n"},
    // M_VERIFY_FAILED (%ls)
    {L"Check after writing FAILED for %ls. Do not use it; delete it and report this.\n",
     L"%ls の書き込み後の検証に失敗しました。使わずに削除し、報告してください。\n",
     L"%ls 寫入後驗證失敗。請不要使用，刪除它並回報。\n"},
    // M_NEXT_COPY (%ls)
    {L"Start the game with %ls from now on (make a shortcut to it if you use one).\n",
     L"今後は %ls でゲームを起動してください（ショートカットを使う場合はこちらに作り直してください）。\n",
     L"之後請用 %ls 啟動遊戲（若使用捷徑，請改指向它）。\n"},
    // M_NEXT_INPLACE
    {L"Start the game as before.\n", L"これまでどおりゲームを起動してください。\n", L"照平常的方式啟動遊戲即可。\n"},
    // M_PRESS_ENTER
    {L"\nPress Enter to close.", L"\nEnter キーで閉じます。", L"\n按 Enter 關閉。"},
    // M_BAD_OPTION (%ls)
    {L"Unknown option: %ls\n", L"不明なオプション：%ls\n", L"不明的選項：%ls\n"},
    // M_RESTORE_UNKNOWN
    {L"--restore only works on a file this program knows (or with --force).\n",
     L"--restore はこのプログラムが知っているファイルにだけ使えます（または --force）。\n",
     L"--restore 只能用在本程式認得的檔案上（或加 --force）。\n"},
};

bool g_console = false;
HANDLE g_out = INVALID_HANDLE_VALUE;

void Write(const std::wstring &s) {
    DWORD n = 0;
    if (g_console) {
        WriteConsoleW(g_out, s.c_str(), DWORD(s.size()), &n, nullptr);
        return;
    }
    // Redirected: UTF-8 (tests read it).  Convert \n to \r\n so it opens cleanly in Notepad.
    std::wstring crlf;
    for (wchar_t c : s) {
        if (c == L'\n') crlf += L'\r';
        crlf += c;
    }
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, crlf.c_str(), int(crlf.size()), nullptr, 0, nullptr, nullptr);
    std::string u(size_t(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, crlf.c_str(), int(crlf.size()), &u[0], bytes, nullptr, nullptr);
    WriteFile(g_out, u.data(), DWORD(u.size()), &n, nullptr);
}

void Say(Msg m, ...) {
    wchar_t buffer[4096];
    va_list args;
    va_start(args, m);
    _vsnwprintf_s(buffer, _countof(buffer), _TRUNCATE, kText[m][g_lang], args);
    va_end(args);
    Write(buffer);
}

// ---- the files this program knows --------------------------------------------------------------------------------------

struct Known {
    const wchar_t *md5;
    DWORD size;
    bool laa;                 // the LAA flag is on in this file
    bool safeDisc;
    const wchar_t *pairMd5;   // the same file with the flag flipped (what patching / restoring must produce)
    const wchar_t *what[3];
};

const Known kKnown[] = {
    {L"ff5e1c9ffb508722d61b745edfc77313", 2965504, false, false, L"0e20282a66619b71abc8c20a9f8616b9",
     {L"nfshp2.exe v2.42 (without SafeDisc) -- the version the mods are made for",
      L"nfshp2.exe v2.42（SafeDisc なし）-- mod が対象とするバージョン",
      L"nfshp2.exe v2.42（無 SafeDisc）-- mod 所針對的版本"}},
    {L"0e20282a66619b71abc8c20a9f8616b9", 2965504, true, false, L"ff5e1c9ffb508722d61b745edfc77313",
     {L"nfshp2.exe v2.42 (without SafeDisc) with the LAA flag",
      L"nfshp2.exe v2.42（SafeDisc なし）LAA 適用済み",
      L"nfshp2.exe v2.42（無 SafeDisc）已加 LAA 旗標"}},
    {L"1201704dd896e65ae11a823487cbbc23", 3715461, false, true, nullptr,
     {L"nfshp2.exe from the CD (SafeDisc)", L"CD 版 nfshp2.exe（SafeDisc）", L"光碟版 nfshp2.exe（SafeDisc）"}},
};

const Known *FindKnown(const std::wstring &md5) {
    for (const Known &k : kKnown) {
        if (md5 == k.md5) return &k;
    }
    return nullptr;
}

// ---- file helpers ---------------------------------------------------------------------------------------------------

bool ReadAll(const std::wstring &path, std::vector<unsigned char> &out, DWORD &error) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        return false;
    }
    LARGE_INTEGER size = {};
    bool ok = GetFileSizeEx(h, &size) != 0 && size.QuadPart > 0 && size.QuadPart < (64ll << 20);
    if (ok) {
        out.resize(size_t(size.QuadPart));
        DWORD got = 0;
        ok = ReadFile(h, out.data(), DWORD(out.size()), &got, nullptr) != 0 && got == out.size();
    }
    error = ok ? 0 : (GetLastError() != 0 ? GetLastError() : ERROR_READ_FAULT);
    CloseHandle(h);
    return ok;
}

bool Exists(const std::wstring &path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::wstring Md5(const std::vector<unsigned char> &data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    unsigned char digest[16] = {};
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_MD5_ALGORITHM, nullptr, 0) != 0) return L"";
    bool ok = BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0 &&
              BCryptHashData(hash, const_cast<unsigned char *>(data.data()), ULONG(data.size()), 0) == 0 &&
              BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0;
    if (hash) BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) return L"";
    wchar_t text[33] = {};
    for (int i = 0; i < 16; ++i) swprintf_s(text + i * 2, 3, L"%02x", digest[i]);
    return text;
}

// Where FileHeader.Characteristics lives, or 0 when this is not a 32-bit i386 PE image.  `safeDisc` = it has the SafeDisc
// sections (stxt774 / stxt371, the CD build of HP2; other SafeDisc games name them the same way).
size_t CharacteristicsOffset(const std::vector<unsigned char> &f, bool &safeDisc) {
    safeDisc = false;
    if (f.size() < 0x200 || f[0] != 'M' || f[1] != 'Z') return 0;
    DWORD peOffset = 0;
    std::memcpy(&peOffset, &f[0x3C], 4);
    if (peOffset < 0x40 || size_t(peOffset) + 24 + 0x60 > f.size()) return 0;
    if (std::memcmp(&f[peOffset], "PE\0\0", 4) != 0) return 0;
    WORD machine = 0, sections = 0, optionalSize = 0, characteristics = 0, magic = 0;
    std::memcpy(&machine, &f[peOffset + 4], 2);
    std::memcpy(&sections, &f[peOffset + 6], 2);
    std::memcpy(&optionalSize, &f[peOffset + 20], 2);
    std::memcpy(&characteristics, &f[peOffset + 22], 2);
    std::memcpy(&magic, &f[peOffset + 24], 2);
    if (machine != IMAGE_FILE_MACHINE_I386 || magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) return 0;
    if ((characteristics & IMAGE_FILE_EXECUTABLE_IMAGE) == 0 || (characteristics & IMAGE_FILE_DLL) != 0) return 0;
    const size_t table = size_t(peOffset) + 24 + optionalSize;
    if (table + size_t(sections) * 40 > f.size()) return 0;
    for (WORD i = 0; i < sections; ++i) {
        const char *name = reinterpret_cast<const char *>(&f[table + size_t(i) * 40]);
        if (std::strncmp(name, "stxt774", 8) == 0 || std::strncmp(name, "stxt371", 8) == 0) safeDisc = true;
    }
    return size_t(peOffset) + 22;
}

bool HasLaa(const std::vector<unsigned char> &f, size_t at) { return (f[at] & IMAGE_FILE_LARGE_ADDRESS_AWARE) != 0; }

// Write to "<path>.tmp-<pid>" in the same folder, then move it over `path`.  Returns 0 or the Windows error.
DWORD WriteReplace(const std::wstring &path, const std::vector<unsigned char> &data) {
    wchar_t suffix[32];
    swprintf_s(suffix, L".tmp-%lu", GetCurrentProcessId());
    const std::wstring temp = path + suffix;
    HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    DWORD put = 0;
    const bool ok = WriteFile(h, data.data(), DWORD(data.size()), &put, nullptr) != 0 && put == data.size() && FlushFileBuffers(h) != 0;
    DWORD error = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (ok && !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) error = GetLastError();
    if (error != 0) DeleteFileW(temp.c_str());
    return error;
}

// Before changing the exe in place: can it be opened for writing and replaced?  A running game (a mapped image) or another
// program holding it gives a sharing violation; a protected folder gives access denied.  Returns 0 or the Windows error.
DWORD ProbeWritable(const std::wstring &path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    CloseHandle(h);
    return 0;
}

void ReportWriteError(const std::wstring &path, DWORD error) {
    Say(M_WRITE_FAILED, path.c_str(), error);
    if (error == ERROR_ACCESS_DENIED) Say(M_ACCESS_DENIED);
    if (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION || error == ERROR_USER_MAPPED_FILE) Say(M_IN_USE);
}

// Read `path` back and check it is `expected` byte for byte.
bool Verify(const std::wstring &path, const std::vector<unsigned char> &expected) {
    std::vector<unsigned char> back;
    DWORD error = 0;
    return ReadAll(path, back, error) && back == expected;
}

std::wstring Folder(const std::wstring &path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash + 1);
}

std::wstring Stem(const std::wstring &path) {
    const size_t slash = path.find_last_of(L"\\/");
    std::wstring name = slash == std::wstring::npos ? path : path.substr(slash + 1);
    const size_t dot = name.find_last_of(L'.');
    return dot == std::wstring::npos ? name : name.substr(0, dot);
}

std::wstring FullPath(const std::wstring &path) {
    wchar_t buffer[MAX_PATH * 4];
    const DWORD n = GetFullPathNameW(path.c_str(), _countof(buffer), buffer, nullptr);
    return n == 0 || n >= _countof(buffer) ? path : std::wstring(buffer, n);
}

bool EqualsI(const wchar_t *a, const wchar_t *b) { return _wcsicmp(a, b) == 0; }

// ---- the work -------------------------------------------------------------------------------------------------------

enum Mode { kCopy, kInPlace, kRestore, kCheck };

int Run(Mode mode, bool force, const std::wstring &exePath) {
    std::vector<unsigned char> file;
    DWORD error = 0;
    if (!Exists(exePath)) {
        Say(M_NOT_FOUND, exePath.c_str());
        return 1;
    }
    if (!ReadAll(exePath, file, error)) {
        Say(M_READ_FAILED, exePath.c_str(), error);
        return 1;
    }
    const std::wstring md5 = Md5(file);
    Say(M_FILE, exePath.c_str(), DWORD(file.size()), md5.c_str());
    const Known *known = FindKnown(md5);
    if (known != nullptr) Say(M_KNOWN, known->what[g_lang]);

    bool safeDisc = false;
    const size_t at = CharacteristicsOffset(file, safeDisc);
    if (safeDisc || (known != nullptr && known->safeDisc)) {
        Say(M_SAFEDISC);
        return 2;
    }
    if (at == 0) {
        Say(M_NOT_PE);
        return 2;
    }
    const bool laa = HasLaa(file, at);
    Say(laa ? M_ALREADY_LAA : M_NOT_LAA);
    if (mode == kCheck) return 0;
    if (known == nullptr && !force) {
        Say(M_UNKNOWN);
        return 2;
    }
    if (mode == kRestore || mode == kInPlace) {
        const bool needed = mode == kRestore ? laa : !laa;
        error = needed ? ProbeWritable(exePath) : 0;
        if (error != 0) {
            ReportWriteError(exePath, error);
            return 1;
        }
    }

    // ---- restore: clear the flag in place
    if (mode == kRestore) {
        if (!laa) {
            Say(M_NOTHING_TO_RESTORE);
            return 0;
        }
        std::vector<unsigned char> plain = file;
        plain[at] = static_cast<unsigned char>(plain[at] & ~IMAGE_FILE_LARGE_ADDRESS_AWARE);
        if (known != nullptr && Md5(plain) != known->pairMd5) {   // cannot happen for a known file; guards the table
            Say(M_VERIFY_FAILED, exePath.c_str());
            return 1;
        }
        error = WriteReplace(exePath, plain);
        if (error != 0) {
            ReportWriteError(exePath, error);
            return 1;
        }
        if (!Verify(exePath, plain)) {
            Say(M_VERIFY_FAILED, exePath.c_str());
            return 1;
        }
        Say(M_RESTORED, exePath.c_str());
        return 0;
    }

    std::vector<unsigned char> patched = file;
    patched[at] = static_cast<unsigned char>(patched[at] | IMAGE_FILE_LARGE_ADDRESS_AWARE);
    if (known != nullptr && !known->laa && Md5(patched) != known->pairMd5) {
        Say(M_VERIFY_FAILED, exePath.c_str());
        return 1;
    }

    // ---- copy (default): <stem>_laa.exe next to it
    if (mode == kCopy) {
        if (laa) return 0;   // "LAA flag is ON" was said: nothing to copy
        const std::wstring target = Folder(exePath) + Stem(exePath) + L"_laa.exe";
        if (Exists(target)) {
            std::vector<unsigned char> there;
            if (ReadAll(target, there, error) && there == patched) {
                Say(M_COPY_EXISTS_SAME, target.c_str());
                Say(M_NEXT_COPY, target.c_str());
                return 0;
            }
            if (!force) {
                Say(M_COPY_EXISTS_OTHER, target.c_str());
                Say(M_NEED_FORCE);
                return 2;
            }
        }
        error = WriteReplace(target, patched);
        if (error != 0) {
            ReportWriteError(target, error);
            return 1;
        }
        if (!Verify(target, patched)) {
            Say(M_VERIFY_FAILED, target.c_str());
            return 1;
        }
        Say(M_WROTE_COPY, target.c_str(), exePath.substr(Folder(exePath).size()).c_str());
        Say(M_NEXT_COPY, target.c_str());
        return 0;
    }

    // ---- in place, keeping <exe>.before-laa
    if (laa) return 0;
    const std::wstring backup = exePath + L".before-laa";
    bool backupDone = false;
    if (Exists(backup)) {
        std::vector<unsigned char> there;
        if (ReadAll(backup, there, error) && there == file) {
            backupDone = true;
        } else if (!force) {
            Say(M_BACKUP_OTHER, backup.c_str());
            Say(M_NEED_FORCE);
            return 2;
        }
    }
    if (!backupDone) {
        error = WriteReplace(backup, file);
        if (error != 0) {
            ReportWriteError(backup, error);
            return 1;
        }
        if (!Verify(backup, file)) {
            Say(M_VERIFY_FAILED, backup.c_str());
            return 1;
        }
    }
    Say(M_BACKUP, backup.c_str());
    error = WriteReplace(exePath, patched);
    if (error != 0) {
        ReportWriteError(exePath, error);
        return 1;
    }
    if (!Verify(exePath, patched)) {
        Say(M_VERIFY_FAILED, exePath.c_str());
        return 1;
    }
    Say(M_WROTE_INPLACE, exePath.c_str());
    Say(M_NEXT_INPLACE);
    return 0;
}

Lang DefaultLang() {
    switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
    case LANG_JAPANESE: return kJa;
    case LANG_CHINESE: return kZh;
    default: return kEn;
    }
}

}  // namespace

int wmain() {
    g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD consoleMode = 0;
    g_console = GetConsoleMode(g_out, &consoleMode) != 0;
    g_lang = DefaultLang();

    // Started by double-click or drag-and-drop: the console window is ours alone (and would close at once at the end).
    DWORD processes[2] = {};
    const bool ownWindow = g_console && GetConsoleProcessList(processes, 2) == 1;
    if (ownWindow) SetConsoleTitleW(L"NFSHP2 LAA Patcher " PATCHER_VERSION);

    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    Mode mode = kCopy;
    bool force = false, yes = false, usage = false;
    std::wstring path;
    for (int i = 1; argv != nullptr && i < argc; ++i) {
        const wchar_t *a = argv[i];
        if (EqualsI(a, L"--in-place")) mode = kInPlace;
        else if (EqualsI(a, L"--restore")) mode = kRestore;
        else if (EqualsI(a, L"--check")) mode = kCheck;
        else if (EqualsI(a, L"--copy")) mode = kCopy;
        else if (EqualsI(a, L"--force")) force = true;
        else if (EqualsI(a, L"--yes")) yes = true;
        else if (EqualsI(a, L"--help") || EqualsI(a, L"-h") || EqualsI(a, L"/?")) usage = true;
        else if (EqualsI(a, L"--lang") && i + 1 < argc) {
            ++i;
            g_lang = EqualsI(argv[i], L"ja") ? kJa : EqualsI(argv[i], L"zh") ? kZh : kEn;
        } else if (a[0] == L'-' && a[1] == L'-') {
            Say(M_BAD_OPTION, a);
            usage = true;
        } else path = a;
    }

    Say(M_TITLE);
    int result = 0;
    if (usage) {
        Say(M_USAGE);
        result = 1;
    } else {
        if (path.empty()) {
            // Next to this program first (the double-click case), then the current folder.
            wchar_t self[MAX_PATH * 4];
            const DWORD n = GetModuleFileNameW(nullptr, self, _countof(self));
            const std::wstring beside = Folder(std::wstring(self, n)) + L"nfshp2.exe";
            path = Exists(beside) || !Exists(L"nfshp2.exe") ? beside : FullPath(L"nfshp2.exe");
        }
        result = Run(mode, force, FullPath(path));
    }

    if (!yes && ownWindow) {
        Say(M_PRESS_ENTER);
        wchar_t buffer[8];
        DWORD got = 0;
        ReadConsoleW(GetStdHandle(STD_INPUT_HANDLE), buffer, _countof(buffer), &got, nullptr);
    }
    if (argv) LocalFree(argv);
    return result;
}
