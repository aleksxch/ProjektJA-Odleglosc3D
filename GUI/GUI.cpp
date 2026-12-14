/*
 * Plik:     GUI.cpp
 * Projekt:  Języki Asemblerowe - odległość euklidesowa w 3D (C++ vs ASM x64)
 * Autor:    Aleksandra Chodyra
 * Temat:    Obliczanie odległości między dużą liczbą par punktów w przestrzeni 3D
 * Opis:     Aplikacja okienkowa Win32. Użytkownik podaje liczbę punktów N,
 *           liczbę wątków (1-64) i liczbę powtórzeń, wybiera bibliotekę
 *           (CppDll.dll lub AsmDll.dll) i uruchamia obliczenia. Program
 *           losuje dane, dzieli je równo między wątki, mierzy czas
 *           (QueryPerformanceCounter), sprawdza poprawność wyniku wzorcem
 *           w C++ i pokazuje czas. Biblioteka ładowana dynamicznie
 *           (LoadLibrary/GetProcAddress), więc przełączanie C++ <-> ASM
 *           nie wymaga restartu. Przycisk "Seria pomiarów" automatycznie
 *           mierzy kombinacje N x wątki dla obu bibliotek i dopisuje wiersze
 *           do pliku wyniki.csv (obok GUI.exe) - dane do wykresów w Excelu.
 * Algorytm: d = sqrt((x1-x2)^2 + (y1-y2)^2 + (z1-z2)^2).
 *           Podział pracy: wątek t dostaje n/threads punktów, a pierwsze
 *           (n % threads) wątków po jednym więcej. Wątek powtarza obliczenie
 *           'reps' razy, żeby czas pomiaru był rzędu sekundy i nie dominował
 *           go koszt tworzenia wątków.
 * Wersja:   1.1 (2026-11-17)
 * Historia: 0.1 - okno, walidacja, jedna biblioteka
 *           0.2 - dynamiczne ładowanie DLL, wątki, pomiar czasu
 *           0.3 - powtórzenia wewnątrz wątku, kontrola poprawności
 *           1.0 - działający pasek postępu, seria pomiarów do CSV, komentarze
 *           1.1 - pole 'Złożoność (rundy)': więcej obliczeń na punkt
 */
#include <windows.h>
#include <commctrl.h>
#include <cstdio>
#include <cstdlib>
#include <malloc.h>
#include <cmath>
#include "..\CppDll\common.h"   // ten sam struct co w DLL

// typ wskaźnika na funkcję z DLL-ki
typedef void (*DistFunc)(const DistParams*, int, int);
#pragma comment(lib, "comctl32.lib")

// ID kontrolek
#define ID_EDIT_N       101   // pole: liczba punktów
#define ID_EDIT_THREADS 102   // pole: liczba wątków (1-64)
#define ID_RADIO_CPP    103   // wybór biblioteki C++
#define ID_RADIO_ASM    104   // wybór biblioteki ASM
#define ID_BTN_START    105   // przycisk Start
#define ID_PROGRESS     106   // pasek postępu
#define ID_LABEL_TIME   107   // etykieta z czasem
#define ID_EDIT_REPS    108   // pole: liczba powtórzeń
#define ID_EDIT_TAG     109   // pole: etykieta trybu kompilacji (np. O2, O1)
#define ID_BTN_SERIES   110   // przycisk: seria pomiarów
#define ID_EDIT_ROUNDS  111   // pole: złożoność (dodatkowe rundy na punkt)
#define MAX_ROUNDS      100000
#define MAX_REPS        10000000
#define PROG_RANGE      1000  // zakres paska postępu

static bool g_busy = false;   // true w trakcie pomiaru (blokuje przyciski i zamykanie)

/*
 * Make
 * Opis:    tworzy kontrolkę potomną i ustawia jej domyślną czcionkę GUI
 * Wejście: parent - okno rodzic; cls - klasa; text - napis; style - style dodatkowe;
 *          x,y,w,h - położenie i rozmiar; id - identyfikator kontrolki
 * Wyjście: uchwyt utworzonej kontrolki
 */
static HWND Make(HWND parent, LPCWSTR cls, LPCWSTR text, DWORD style,
    int x, int y, int w, int h, int id)
{
    HWND c = CreateWindowW(cls, text, WS_CHILD | WS_VISIBLE | style,
        x, y, w, h, parent, (HMENU)(INT_PTR)id,
        GetModuleHandle(nullptr), nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    return c;
}

// Dane dla jednego wątku
struct ThreadArg {
    DistFunc f;                 // funkcja z DLL
    const DistParams* p;        // paczka wskaźników na tablice
    int start, count;           // zakres punktów tego wątku
    int reps;                   // ile razy powtórzyć obliczenie
    volatile LONG* progress;    // (tylko wątek 0) licznik wykonanych powtórzeń, albo nullptr
};

/*
 * ThreadProc
 * Opis:    funkcja wątku - woła bibliotekę 'reps' razy dla swojego kawałka tablic
 * Wejście: arg - wskaźnik na ThreadArg
 * Wyjście: 0
 */
static DWORD WINAPI ThreadProc(LPVOID arg)
{
    ThreadArg* a = (ThreadArg*)arg;
    for (int r = 0; r < a->reps; r++) {
        a->f(a->p, a->start, a->count);
        if (a->progress) *a->progress = r + 1;   // zwykły zapis, GUI tylko go odczytuje
    }
    return 0;
}

/*
 * PumpMessages
 * Opis:    obsługuje zakolejkowane komunikaty okna, żeby GUI nie "zamarzało"
 *          i pasek postępu był odrysowywany w trakcie pomiaru
 */
static void PumpMessages()
{
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}

/*
 * CountMismatches
 * Opis:    sprawdza, czy wynik z DLL zgadza się z prostym wzorem w C++
 * Wejście: p - paczka z danymi i wynikiem; n - liczba punktów
 * Wyjście: liczba punktów, w których wynik różni się od wzoru (0 = poprawnie)
 */
static UINT CountMismatches(const DistParams& p, UINT n)
{
    UINT bad = 0;
    for (UINT i = 0; i < n; i++) {
        float dx = p.x1[i] - p.x2[i];
        float dy = p.y1[i] - p.y2[i];
        float dz = p.z1[i] - p.z2[i];
        float ref = sqrtf(dx * dx + dy * dy + dz * dz);
        if (p.out[i] != ref) bad++;   // porównanie co do bitu
    }
    return bad;
}

/*
 * LoadDistLib
 * Opis:    ładuje CppDll.dll lub AsmDll.dll z folderu GUI.exe i pobiera Distance3D
 * Wejście: useAsm - true: ASM, false: C++
 * Wyjście: uchwyt modułu (do FreeLibrary) albo nullptr; *f = funkcja
 */
static HMODULE LoadDistLib(HWND hWnd, bool useAsm, DistFunc* f)
{
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    *(wcsrchr(path, L'\\') + 1) = 0;                       // zostaw sam folder
    wcscat_s(path, MAX_PATH, useAsm ? L"AsmDll.dll" : L"CppDll.dll");

    HMODULE h = LoadLibraryW(path);
    if (!h) { MessageBoxW(hWnd, L"Nie mogę załadować DLL.", L"Błąd", MB_ICONERROR); return nullptr; }

    *f = (DistFunc)GetProcAddress(h, "Distance3D");
    if (!*f) {
        MessageBoxW(hWnd, L"Nie znaleziono funkcji Distance3D.", L"Błąd", MB_ICONERROR);
        FreeLibrary(h);
        return nullptr;
    }
    return h;
}

/*
 * AllocData
 * Opis:    alokuje 7 tablic (6 wejściowych + wynik) wyrównanych do 32 B
 *          i wypełnia wejściowe pseudolosowo (0..100)
 * Wyjście: true, gdy się udało
 */
static bool AllocData(float* buf[7], UINT n)
{
    bool ok = true;
    for (int i = 0; i < 7; i++) {
        buf[i] = (float*)_aligned_malloc((size_t)n * sizeof(float), 32);
        if (!buf[i]) ok = false;
    }
    if (!ok) return false;

    UINT s = 12345u;                                  // prosty generator LCG (szybszy niż rand)
    for (int i = 0; i < 6; i++)
        for (UINT j = 0; j < n; j++) {
            s = s * 1664525u + 1013904223u;
            buf[i][j] = (float)(s >> 8) / 16777216.0f * 100.0f;
        }
    return true;
}

// Zwalnia tablice z AllocData (_aligned_free(nullptr) jest bezpieczne)
static void FreeData(float* buf[7])
{
    for (int i = 0; i < 7; i++) { _aligned_free(buf[i]); buf[i] = nullptr; }
}

/*
 * RunThreads
 * Opis:    dzieli n punktów między 'threads' wątków, uruchamia je, czeka
 *          (odświeżając pasek postępu) i mierzy czas
 * Wejście: f - funkcja DLL; p - dane; n - liczba punktów; threads - liczba wątków;
 *          reps - powtórzenia; progBase, progSpan - fragment paska (0..1) dla tego pomiaru
 * Wyjście: *totalMs = czas całkowity [ms]; zwraca true, gdy wszystkie wątki ruszyły
 */
static bool RunThreads(HWND hWnd, DistFunc f, const DistParams& p, UINT n,
    UINT threads, UINT reps, double progBase, double progSpan, double* totalMs)
{
    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);

    // podział: każdy wątek dostaje n/threads punktów, pierwsze (n % threads) po jednym więcej
    ThreadArg args[64];
    HANDLE th[64] = {};
    volatile LONG done = 0;
    int base = n / threads, rest = n % threads, pos = 0;
    for (UINT t = 0; t < threads; t++) {
        int cnt = base + ((int)t < rest ? 1 : 0);
        args[t] = { f, &p, pos, cnt, (int)reps, t == 0 ? &done : nullptr };
        pos += cnt;
    }

    QueryPerformanceCounter(&t0);
    UINT started = 0;
    for (UINT t = 0; t < threads; t++) {
        th[t] = CreateThread(nullptr, 0, ThreadProc, &args[t], 0, nullptr);
        if (!th[t]) break;
        started++;
    }

    // czekamy partiami po 30 ms, między nimi odświeżamy pasek i komunikaty okna
    if (started > 0) {
        for (;;) {
            DWORD w = WaitForMultipleObjects(started, th, TRUE, 30);
            if (w != WAIT_TIMEOUT) break;
            double frac = (double)done / (double)reps;
            SendDlgItemMessageW(hWnd, ID_PROGRESS, PBM_SETPOS,
                (WPARAM)((progBase + progSpan * frac) * PROG_RANGE), 0);
            PumpMessages();
        }
    }
    QueryPerformanceCounter(&t1);

    for (UINT t = 0; t < started; t++) CloseHandle(th[t]);
    SendDlgItemMessageW(hWnd, ID_PROGRESS, PBM_SETPOS,
        (WPARAM)((progBase + progSpan) * PROG_RANGE), 0);

    *totalMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;
    return started == threads;
}

// Ustawia/blokuje przyciski na czas pomiaru
static void SetBusy(HWND hWnd, bool busy)
{
    g_busy = busy;
    EnableWindow(GetDlgItem(hWnd, ID_BTN_START), !busy);
    EnableWindow(GetDlgItem(hWnd, ID_BTN_SERIES), !busy);
}

/*
 * RunTest
 * Opis:    pojedynczy pomiar wg ustawień z okna: walidacja, ładowanie DLL,
 *          dane, wątki, czas, kontrola poprawności, wynik w etykiecie
 */
static void RunTest(HWND hWnd)
{
    // --- walidacja N ---
    BOOL ok;
    UINT n = GetDlgItemInt(hWnd, ID_EDIT_N, &ok, FALSE);
    if (!ok || n < 1 || n > 50000000) {
        MessageBoxW(hWnd, L"N musi być w zakresie 1 - 50 000 000.", L"Błąd", MB_ICONWARNING);
        return;
    }

    // --- walidacja liczby wątków ---
    UINT threads = GetDlgItemInt(hWnd, ID_EDIT_THREADS, &ok, FALSE);
    if (!ok || threads < 1 || threads > 64) {
        MessageBoxW(hWnd, L"Liczba wątków musi być w zakresie 1 - 64.", L"Błąd", MB_ICONWARNING);
        return;
    }

    // --- walidacja powtórzeń ---
    UINT reps = GetDlgItemInt(hWnd, ID_EDIT_REPS, &ok, FALSE);
    if (!ok || reps < 1 || reps > MAX_REPS) {
        MessageBoxW(hWnd, L"Powtórzenia: 1 - 10 000 000.", L"Błąd", MB_ICONWARNING);
        return;
    }

    UINT rounds = GetDlgItemInt(hWnd, ID_EDIT_ROUNDS, &ok, FALSE);
    if (!ok || rounds > MAX_ROUNDS) {
        MessageBoxW(hWnd, L"Złożoność (rundy): 0 - 100 000.", L"Błąd", MB_ICONWARNING);
        return;
    }

    bool useAsm = IsDlgButtonChecked(hWnd, ID_RADIO_ASM) == BST_CHECKED;
    DistFunc f = nullptr;
    HMODULE h = LoadDistLib(hWnd, useAsm, &f);
    if (!h) return;

    SetBusy(hWnd, true);
    SendDlgItemMessageW(hWnd, ID_PROGRESS, PBM_SETPOS, 0, 0);
    SetDlgItemTextW(hWnd, ID_LABEL_TIME, L"Liczę...");
    PumpMessages();

    float* buf[7] = {};
    if (AllocData(buf, n)) {
        DistParams p = { buf[0], buf[1], buf[2], buf[3], buf[4], buf[5], buf[6], (int)rounds, 0 };
        double total = 0;
        if (RunThreads(hWnd, f, p, n, threads, reps, 0.0, 1.0, &total)) {
            UINT bad = CountMismatches(p, n);
            if (bad) {
                wchar_t m[96];
                swprintf_s(m, L"UWAGA: %u z %u wyników różni się od wzoru C++!", bad, n);
                MessageBoxW(hWnd, m, L"Poprawność", MB_ICONWARNING);
            }
            wchar_t txt[128];
            swprintf_s(txt, L"Łącznie: %.1f ms | Średnio: %.4f ms | Poprawność: %s",
                total, total / reps, bad ? L"BŁĄD" : L"OK");
            SetDlgItemTextW(hWnd, ID_LABEL_TIME, txt);
        }
        else {
            MessageBoxW(hWnd, L"Nie udało się utworzyć wątków.", L"Błąd", MB_ICONERROR);
        }
    }
    else {
        MessageBoxW(hWnd, L"Brak pamięci. Zmniejsz N.", L"Błąd", MB_ICONERROR);
    }

    FreeData(buf);
    FreeLibrary(h);   // zwalniamy DLL, więc następny klik może wziąć drugą bibliotekę
    SetBusy(hWnd, false);
}

/*
 * RunSeries
 * Opis:    seria pomiarów: N = {10^4, 10^5, 10^6, 10^7} x wątki = {1,2,4,8,16,32,64}
 *          x biblioteki {C++, ASM}. Liczba powtórzeń dobrana tak, by każdy
 *          pomiar wykonywał ok. 10^9 obliczeń punktów. Wyniki dopisywane do
 *          wyniki.csv (separator ';', do otwarcia w Excelu) z etykietą z pola
 *          "Tryb" (np. O2 albo O1 - ustawiasz ją sama zgodnie z kompilacją DLL).
 */
static void RunSeries(HWND hWnd)
{
    const UINT Ns[]  = { 10000, 100000, 1000000, 10000000 };
    const UINT Ths[] = { 1, 2, 4, 8, 16, 32, 64 };
    const double WORK = 1e9;                      // docelowa liczba obliczeń punktów na pomiar

    wchar_t tag[32];
    GetDlgItemTextW(hWnd, ID_EDIT_TAG, tag, 32);

    BOOL okR;
    UINT rounds = GetDlgItemInt(hWnd, ID_EDIT_ROUNDS, &okR, FALSE);
    if (!okR || rounds > MAX_ROUNDS) {
        MessageBoxW(hWnd, L"Złożoność (rundy): 0 - 100 000.", L"Błąd", MB_ICONWARNING);
        return;
    }

    wchar_t csv[MAX_PATH];
    GetModuleFileNameW(nullptr, csv, MAX_PATH);
    *(wcsrchr(csv, L'\\') + 1) = 0;
    wcscat_s(csv, MAX_PATH, L"wyniki.csv");

    FILE* fp = nullptr;
    if (_wfopen_s(&fp, csv, L"a") != 0 || !fp) {
        MessageBoxW(hWnd, L"Nie mogę otworzyć wyniki.csv do zapisu (zamknij go w Excelu).", L"Błąd", MB_ICONERROR);
        return;
    }
    fseek(fp, 0, SEEK_END);
    if (ftell(fp) == 0)
        fprintf(fp, "tryb;rundy;biblioteka;N;watki;powtorzenia;lacznie_ms;srednio_ms;ns_na_punkt;bledy\n");

    SetBusy(hWnd, true);
    SendDlgItemMessageW(hWnd, ID_PROGRESS, PBM_SETPOS, 0, 0);

    const int nN = 4, nT = 7;
    const int totalRuns = nN * nT * 2;
    int run = 0;
    bool abort = false;

    for (int ni = 0; ni < nN && !abort; ni++) {
        UINT n = Ns[ni];
        UINT reps = (UINT)(WORK / ((double)n * (1.0 + 4.0 * rounds)));   // więcej rund = mniej powtórzeń
        if (reps < 1) reps = 1;

        float* buf[7] = {};
        if (!AllocData(buf, n)) { FreeData(buf); MessageBoxW(hWnd, L"Brak pamięci.", L"Błąd", MB_ICONERROR); break; }
        DistParams p = { buf[0], buf[1], buf[2], buf[3], buf[4], buf[5], buf[6], (int)rounds, 0 };

        for (int lib = 0; lib < 2 && !abort; lib++) {          // 0 = C++, 1 = ASM
            DistFunc f = nullptr;
            HMODULE h = LoadDistLib(hWnd, lib == 1, &f);
            if (!h) { abort = true; break; }

            for (int ti = 0; ti < nT; ti++) {
                UINT threads = Ths[ti];
                wchar_t st[128];
                swprintf_s(st, L"Seria %d/%d: %s, N=%u, wątki=%u", run + 1, totalRuns,
                    lib ? L"ASM" : L"C++", n, threads);
                SetDlgItemTextW(hWnd, ID_LABEL_TIME, st);

                memset(buf[6], 0, (size_t)n * sizeof(float));
                double total = 0;
                if (!RunThreads(hWnd, f, p, n, threads, reps,
                    (double)run / totalRuns, 1.0 / totalRuns, &total)) { abort = true; break; }

                UINT bad = CountMismatches(p, n);
                fprintf(fp, "%ls;%u;%s;%u;%u;%u;%.3f;%.5f;%.4f;%u\n", tag, rounds,
                    lib ? "ASM" : "CPP", n, threads, reps, total, total / reps,
                    total * 1e6 / ((double)reps * n), bad);   // ns na punkt (razem z rundami)
                fflush(fp);
                run++;
            }
            FreeLibrary(h);
        }
        FreeData(buf);
    }

    fclose(fp);
    SetDlgItemTextW(hWnd, ID_LABEL_TIME, abort ? L"Seria przerwana." : L"Seria gotowa: wyniki.csv obok GUI.exe");
    SetBusy(hWnd, false);
}

/*
 * WndProc
 * Opis:    procedura okna głównego: tworzy kontrolki (WM_CREATE), obsługuje
 *          przyciski (WM_COMMAND), blokuje zamknięcie w trakcie pomiaru
 */
LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        Make(hWnd, L"STATIC", L"Liczba punktów (N):", 0, 20, 20, 150, 20, 0);
        Make(hWnd, L"EDIT", L"10000000", WS_BORDER | ES_NUMBER, 180, 18, 180, 24, ID_EDIT_N);

        Make(hWnd, L"STATIC", L"Liczba wątków (1-64):", 0, 20, 55, 150, 20, 0);
        Make(hWnd, L"EDIT", L"4", WS_BORDER | ES_NUMBER, 180, 53, 180, 24, ID_EDIT_THREADS);

        Make(hWnd, L"STATIC", L"Powtórzenia:", 0, 20, 90, 150, 20, 0);
        Make(hWnd, L"EDIT", L"1000", WS_BORDER | ES_NUMBER, 180, 88, 180, 24, ID_EDIT_REPS);

        Make(hWnd, L"STATIC", L"Złożoność (rundy):", 0, 20, 125, 150, 20, 0);
        Make(hWnd, L"EDIT", L"0", WS_BORDER | ES_NUMBER, 180, 123, 180, 24, ID_EDIT_ROUNDS);

        Make(hWnd, L"STATIC", L"Tryb (do serii: O2/O1):", 0, 20, 160, 150, 20, 0);
        Make(hWnd, L"EDIT", L"O2", WS_BORDER, 180, 158, 180, 24, ID_EDIT_TAG);

        Make(hWnd, L"BUTTON", L"C++", BS_AUTORADIOBUTTON | WS_GROUP, 20, 195, 100, 22, ID_RADIO_CPP);
        Make(hWnd, L"BUTTON", L"ASM", BS_AUTORADIOBUTTON, 130, 195, 100, 22, ID_RADIO_ASM);
        CheckRadioButton(hWnd, ID_RADIO_CPP, ID_RADIO_ASM, ID_RADIO_CPP);

        Make(hWnd, L"BUTTON", L"Start", BS_PUSHBUTTON, 20, 230, 340, 32, ID_BTN_START);
        Make(hWnd, L"BUTTON", L"Seria pomiarów (zapis do wyniki.csv)", BS_PUSHBUTTON, 20, 270, 340, 32, ID_BTN_SERIES);
        HWND pb = Make(hWnd, PROGRESS_CLASSW, L"", 0, 20, 315, 340, 22, ID_PROGRESS);
        SendMessageW(pb, PBM_SETRANGE32, 0, PROG_RANGE);
        Make(hWnd, L"STATIC", L"Czas: -", 0, 20, 350, 340, 40, ID_LABEL_TIME);
        return 0;
    }

    case WM_COMMAND:
        if (HIWORD(wParam) == BN_CLICKED && !g_busy) {
            if (LOWORD(wParam) == ID_BTN_START)  RunTest(hWnd);
            if (LOWORD(wParam) == ID_BTN_SERIES) RunSeries(hWnd);
        }
        return 0;

    case WM_CLOSE:
        if (g_busy) return 0;          // nie zamykamy w trakcie pomiaru
        DestroyWindow(hWnd);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

/*
 * wWinMain
 * Opis:    punkt wejścia: rejestruje klasę okna, tworzy okno i pętlę komunikatów
 */
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nShow)
{
    InitCommonControls();   // potrzebne dla paska postępu

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"ProjektJAWnd";
    RegisterClassW(&wc);

    HWND hWnd = CreateWindowW(L"ProjektJAWnd", L"Odległość 3D: C++ vs ASM",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 400, 475,
        nullptr, nullptr, hInst, nullptr);
    ShowWindow(hWnd, nShow);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return (int)m.wParam;
}
