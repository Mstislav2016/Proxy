#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsock2.h>
#include <stdio.h>
#include <time.h>
#include <shellapi.h>

#pragma comment(lib, "ws2_32.lib")

#define IDC_LIST 201
#define IDC_IP 202
#define IDC_KEY 203
#define IDC_SNI 204
#define IDC_ADD 205

HWND hMain, hList, hIp, hKey, hSni;
BOOL isMatrix = FALSE;

// Наше Shadow-шифрование (NOT -> Shadow Shift -> XOR)
void shadow_crypt(unsigned char* data, int len, const char* key) {
    int k_len = strlen(key);
    for (int i = 0; i < len; i++) {
        unsigned char b = ~data[i]; // NOT
        b = (b << 3) | (b >> 5);    // Shadow Shift
        data[i] = b ^ key[i % k_len]; // XOR
    }
}

// Генератор мусорного трафика для имитации человеческого серфинга
DWORD WINAPI NoiseGenerator(LPVOID lpParam) {
    SOCKET s = *(SOCKET*)lpParam;
    char noise[128];
    while(isMatrix) {
        int sz = rand() % 128;
        for(int i=0; i<sz; i++) noise[i] = (char)(rand()%256);
        send(s, noise, sz, 0);
        Sleep(rand()%1500 + 500); // Случайные паузы
    }
    return 0;
}

// Поток туннеля с маскировкой под TLS Client Hello
DWORD WINAPI TunnelThread(LPVOID lpParam) {
    char* config = (char*)lpParam;
    char ip[64], key[16], sni[128];
    sscanf(config, "%[^|]| KEY:%[^|]| SNI:%s", ip, key, sni);

    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = {AF_INET, htons(443), inet_addr(ip)};

    if (connect(s, (struct sockaddr*)&addr, sizeof(addr)) == 0) {
        // Формируем фейковый TLS Client Hello
        unsigned char tls[128] = {0x16, 0x03, 0x01, 0x00, 0x61, 0x01, 0x00, 0x00, 0x5D, 0x03, 0x03};
        unsigned char mark[32] = "SHADOW_HANDSHAKE_V56"; // Метка для сервера
        shadow_crypt(mark, 32, key);
        memcpy(tls + 11, mark, 32); // Прячем в поле Random
        sprintf((char*)tls + 43, "SNI:%s", sni);
        
        send(s, (char*)tls, 128, 0);
        
        // Запускаем генератор шума в этом же сокете
        CreateThread(NULL, 0, NoiseGenerator, &s, 0, NULL);

        while(isMatrix) Sleep(100); // Держим соединение активным
    }
    closesocket(s);
    free(config);
    return 0;
}

// --- СИСТЕМНЫЕ ФУНКЦИИ (Admin & Proxy) ---
void EnsureAdmin() {
    char p[MAX_PATH]; GetModuleFileName(NULL, p, MAX_PATH);
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, NULL)) {
        TOKEN_ELEVATION el; DWORD sz;
        GetTokenInformation(GetCurrentProcessToken(), TokenElevation, &el, sizeof(el), &sz);
        if (!el.TokenIsElevated) {
            if ((INT_PTR)ShellExecute(NULL, "open", "schtasks", "/run /tn \"DzenNode56\"", NULL, SW_HIDE) > 32) exit(0);
            SHELLEXECUTEINFO sei = {sizeof(sei), NULL, "runas", p, NULL, NULL, NULL, SW_NORMAL};
            if (ShellExecuteEx(&sei)) exit(0);
        } else {
            char c[1024]; snprintf(c, 1024, "schtasks /create /tn \"DzenNode56\" /tr \"\\\"%s\\\"\" /sc ONCE /st 00:00 /rl HIGHEST /f", p);
            WinExec(c, SW_HIDE);
        }
    }
}

void SetProxy(BOOL en) {
    HKEY k; RegOpenKeyEx(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings", 0, KEY_WRITE, &k);
    DWORD v = en ? 1 : 0; RegSetValueEx(k, "ProxyEnable", 0, REG_DWORD, (BYTE*)&v, 4);
    if(en) RegSetValueEx(k, "ProxyServer", 0, REG_SZ, (BYTE*)"127.0.0.1:1080", 14);
    RegCloseKey(k);
    SendMessageTimeout(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)"Internet Settings", SMTO_ABORTIFHUNG, 2000, NULL);
}

// --- ГРАФИЧЕСКИЙ ИНТЕРФЕЙС ---
void DrawMatrix(HWND h) {
    HDC hdc = GetDC(h); RECT r; GetClientRect(h, &r);
    HBRUSH b = CreateSolidBrush(RGB(5,15,5)); FillRect(hdc, &r, b); DeleteObject(b);
    SetTextColor(hdc, RGB(0, 255, 60)); SetBkMode(hdc, TRANSPARENT);
    for(int i=0; i<60; i++) { char c = (char)(33+rand()%94); TextOut(hdc, rand()%r.right, rand()%r.bottom, &c, 1); }
    ReleaseDC(h, hdc);
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch(m) {
        case WM_CREATE:
            hIp = CreateWindow("EDIT", "Server IP", WS_VISIBLE|WS_CHILD|WS_BORDER, 20, 10, 120, 25, h, (HMENU)IDC_IP, NULL, NULL);
            hKey = CreateWindow("EDIT", "Key (12ch)", WS_VISIBLE|WS_CHILD|WS_BORDER, 150, 10, 90, 25, h, (HMENU)IDC_KEY, NULL, NULL);
            hSni = CreateWindow("EDIT", "SNI (dzen.ru)", WS_VISIBLE|WS_CHILD|WS_BORDER, 20, 40, 220, 25, h, (HMENU)IDC_SNI, NULL, NULL);
            CreateWindow("BUTTON", "ADD", WS_VISIBLE|WS_CHILD, 250, 10, 110, 55, h, (HMENU)IDC_ADD, NULL, NULL);
            hList = CreateWindow("LISTBOX", NULL, WS_VISIBLE|WS_CHILD|LBS_NOTIFY|WS_BORDER|WS_VSCROLL, 20, 80, 340, 110, h, (HMENU)IDC_LIST, NULL, NULL);
            break;
        case WM_COMMAND:
            if(LOWORD(wp) == IDC_ADD) {
                char i[64], k[16], s[128], f[300];
                GetWindowText(hIp, i, 64); GetWindowText(hKey, k, 16); GetWindowText(hSni, s, 128);
                if(strlen(s)<2) strcpy(s, "dzen.ru");
                sprintf(f, "%s | KEY:%s | SNI:%s", i, k, s);
                SendMessage(hList, LB_ADDSTRING, 0, (LPARAM)f);
            }
            if(LOWORD(wp) == IDC_LIST && HIWORD(wp) == LBN_DBLCLK) {
                char* data = malloc(300);
                int idx = SendMessage(hList, LB_GETCURSEL, 0, 0);
                SendMessage(hList, LB_GETTEXT, idx, (LPARAM)data);
                isMatrix = TRUE; SetProxy(TRUE);
                CreateThread(NULL, 0, TunnelThread, data, 0, NULL);
                ShowWindow(hList, 0); ShowWindow(hIp, 0); ShowWindow(hKey, 0); ShowWindow(hSni, 0);
                SetTimer(h, 1, 50, NULL);
            }
            break;
        case WM_KEYDOWN:
            if(wp == 'W' && isMatrix) {
                isMatrix = FALSE; KillTimer(h, 1); SetProxy(FALSE); InvalidateRect(h, 0, 1);
                ShowWindow(hList, 1); ShowWindow(hIp, 1); ShowWindow(hKey, 1); ShowWindow(hSni, 1);
            }
            break;
        case WM_PAINT: if(isMatrix) DrawMatrix(h); break;
        case WM_TIMER: InvalidateRect(h, 0, 0); break;
        case WM_DESTROY: SetProxy(0); PostQuitMessage(0); break;
        default: return DefWindowProc(h, m, wp, lp);
    }
    return 0;
}

int WINAPI WinMain(HINSTANCE hI, HINSTANCE hP, LPSTR l, int n) {
    EnsureAdmin(); WSADATA w; WSAStartup(0x0202, &w); srand(time(0));
    WNDCLASS c = {0}; c.lpfnWndProc = WndProc; c.hInstance = hI; c.hbrBackground = CreateSolidBrush(RGB(30,30,30)); c.lpszClassName = "DZEN56";
    RegisterClass(&c);
    CreateWindow("DZEN56", "Dzen Stealth v5.6 Professional", WS_OVERLAPPEDWINDOW|WS_VISIBLE, 400, 300, 400, 240, 0, 0, hI, 0);
    MSG ms; while(GetMessage(&ms, 0, 0, 0)) { TranslateMessage(&ms); DispatchMessage(&ms); }
    return 0;
}