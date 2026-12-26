#define UNICODE
#define _UNICODE
#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <shellapi.h>
#include <commdlg.h>
#include <stdio.h>
#include <wchar.h>
#include <wctype.h>
#include "libVIIPER.h"
#include "rt.h"

static volatile int g_val[2], g_on[2], g_quit;
static volatile int g_cfg[3] = {1, 1, 0}; /* 再ON量, OFF量, 反応開始位置 */
static const wchar_t *volatile g_status = L"起動中…", *volatile g_hide = L"実機: 未処理";
static wchar_t g_ids[4][512], g_path[512], g_ini[MAX_PATH], g_bg[MAX_PATH];
static int g_nids;
static HANDLE g_in = INVALID_HANDLE_VALUE, g_out = INVALID_HANDLE_VALUE;
static void *g_img;
#define HIDCLI L"C:\\Program Files\\Nefarius Software Solutions\\HidHide\\x64\\HidHideCLI.exe"
static int hidcli(const wchar_t *args) {
    wchar_t cmd[1400];
    swprintf(cmd, 1400, L"\"%ls\" %ls", HIDCLI, args);
    STARTUPINFOW si = {sizeof si};
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) return 0;
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, 10000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return code == 0;
}

static void hide(int on) {
    wchar_t a[1200], exe[MAX_PATH];
    if (on) {
        GetModuleFileNameW(NULL, exe, MAX_PATH);
        swprintf(a, 1200, L"--app-reg \"%ls\"", exe);
        if (!hidcli(a)) { g_hide = L"実機: 隠せません(HidHideを確認/管理者で実行)"; return; }
    }
    int ok = g_nids > 0;
    for (int i = 0; i < g_nids; i++) {
        swprintf(a, 1200, L"%ls \"%ls\"", on ? L"--dev-hide" : L"--dev-unhide", g_ids[i]);
        ok &= hidcli(a);
    }
    if (on) { ok &= hidcli(L"--cloak-on"); g_hide = ok ? L"実機: 非表示にしました" : L"実機: 隠せませんでした"; }
}

/* 同梱インストーラーを管理者権限で実行して終了を待つ */
static int run_setup(const wchar_t *name) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);
    wcscpy(wcsrchr(path, L'\\') + 1, name);
    SHELLEXECUTEINFOW e = {sizeof e};
    e.fMask = SEE_MASK_NOCLOSEPROCESS; e.lpVerb = L"runas"; e.lpFile = path; e.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&e) || !e.hProcess) return 0;
    WaitForSingleObject(e.hProcess, INFINITE);
    CloseHandle(e.hProcess);
    return 1;
}

static int has_usbip(void) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{199505b0-b93d-4521-a8c7-897818e0205a}_is1",
                      0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &k)) return 0;
    RegCloseKey(k);
    return 1;
}

static int has_hidhide(void) { return GetFileAttributesW(HIDCLI) != INVALID_FILE_ATTRIBUTES; }

/* 0: そのまま続行できる / 1: ここで止める */
static int setup(void) {
    int u = has_usbip(), h = has_hidhide();
    if (u && h) return 0;
    if (MessageBoxW(NULL, L"必要なドライバー(usbip-win2 / HidHide)を入れます。\n完了後はPCの再起動が必要です。続けますか?",
                    L"初回セットアップ", MB_YESNO | MB_ICONQUESTION) != IDYES) {
        g_status = L"ドライバー未導入のため停止中"; return 1;
    }
    int ok = 1;
    if (!u) ok &= run_setup(L"USBip-setup.exe");
    if (!h) ok &= run_setup(L"HidHide-setup.exe");
    g_status = ok && has_usbip() && has_hidhide() ? L"導入しました。PCを再起動してから起動してください"
                                                  : L"導入が完了していません。起動し直してください";
    return 1;
}


/* 仮想パッドを作る前に呼ぶので、見つかるのは実機だけ */
static void find_ids(void) {
    GUID g; HidD_GetHidGuid(&g);
    HDEVINFO h = SetupDiGetClassDevsW(&g, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    SP_DEVICE_INTERFACE_DATA itf = {sizeof itf};
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(h, NULL, &g, i, &itf) && g_nids < 4; i++) {
        union { SP_DEVICE_INTERFACE_DETAIL_DATA_W d; BYTE raw[2048]; } u;
        u.d.cbSize = sizeof u.d;
        SP_DEVINFO_DATA dev = {sizeof dev};
        if (!SetupDiGetDeviceInterfaceDetailW(h, &itf, &u.d, sizeof u, NULL, &dev)) continue;
        wchar_t id[512], up[512];
        if (!SetupDiGetDeviceInstanceIdW(h, &dev, id, 512, NULL)) continue;
        for (int k = 0; (up[k] = towupper(id[k])); k++);
        if (wcsstr(up, L"054C") && (wcsstr(up, L"0DF2") || wcsstr(up, L"0CE6"))) {
            if (!g_nids) wcsncpy(g_path, u.d.DevicePath, 511);
            wcscpy(g_ids[g_nids++], id);
        }
    }
    SetupDiDestroyDeviceInfoList(h);
}

static void feedback(DSDeviceHandle h, DSOutputState s) {
    uint8_t rep[DS_OUTPUT_REPORT_SIZE] = {0};
    DWORD n;
    (void)h;
    DualSenseOutputReport(s, rep);
    WriteFile(g_out, rep, sizeof rep < 64 ? sizeof rep : 64, &n, NULL);
}
static void vlog(VIIPERLogLevel l, const char *m) { (void)l; (void)m; }

static DWORD WINAPI worker(LPVOID unused) {
    (void)unused;
    if (setup()) return 0;
    find_ids();
    if (!g_nids) { g_status = L"DualSenseが見つかりません。USB接続して起動し直してください"; return 0; }
    hide(1);
    g_in = CreateFileW(g_path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    g_out = CreateFileW(g_path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (g_in == INVALID_HANDLE_VALUE) { g_status = L"コントローラーを開けません"; return 0; }
    HidD_SetNumInputBuffers(g_in, 2); /* 古い入力を溜めない */
    Calib cal;
    BYTE f[64] = {0x05};
    calib_init(&cal, HidD_GetFeature(g_in, f, 41) ? f : NULL);

    static char addr[] = "127.0.0.1:3241";
    USBServerConfig cfg = {addr, 30000, 5000, 1};
    USBServerHandle srv; DSDeviceHandle dev; GoUint32 bus = 0;
    if (!NewUSBServer(&cfg, &srv, vlog) || !CreateUSBBus(srv, &bus) ||
        !CreateDualSenseEdge(srv, &dev, bus, 1, 0, 0, NULL)) {
        g_status = L"仮想DualSenseを作れません。usbip-win2を確認してください"; return 0;
    }
    SetDualSenseOutputCallback(dev, feedback);
    g_status = L"動作中: 仮想DualSense Edgeへ出力";
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    RT rt[2] = {{0, 0}, {0, 0}};
    while (!g_quit) {
        BYTE r[64];
        DWORD n = 0;
        DSDeviceState s = {0};
        if (!ReadFile(g_in, r, sizeof r, &n, NULL)) {
            SetDualSenseDeviceState(dev, s);
            g_status = L"切断されました。起動し直してください"; break;
        }
        if (n < 64 || r[0] != 1) continue;
        for (int i = 0; i < 2; i++) {
            g_val[i] = (r[5 + i] * 100 + 127) / 255;
            g_on[i] = rt_update(&rt[i], g_val[i], g_cfg[0], g_cfg[1], g_cfg[2]);
        }
        convert(r, &cal, g_on[0], g_on[1], &s);
        SetDualSenseDeviceState(dev, s);
    }
    CloseUSBServer(srv);
    return 0;
}


#define API __declspec(dllexport)
static HANDLE g_th;
API void rt_start(void) { if (!g_th) g_th = CreateThread(NULL, 0, worker, NULL, 0, NULL); }
API void rt_stop(void) { g_quit = 1; if (g_th) { CancelSynchronousIo(g_th); WaitForSingleObject(g_th, 5000); } hide(0); }
API int rt_get(int i) { return i < 2 ? g_val[i & 1] : g_on[i & 1]; }
API void rt_set(int i, int v) { if (i >= 0 && i < 3) g_cfg[i] = v; }
API const wchar_t *rt_text(int i) { return i ? g_hide : g_status; }
