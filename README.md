# Odległość euklidesowa w 3D: C++ kontra asembler x64

Projekt z przedmiotu Języki Asemblerowe.

Autor: Aleksandra Chodyra.

Aplikacja okienkowa (Win32) liczy odległość euklidesową między dużą liczbą par punktów w przestrzeni 3D i porównuje czas działania dwóch bibliotek DLL o identycznej funkcji `Distance3D`:

- **CppDll** – implementacja w C++,
- **AsmDll** – implementacja w asemblerze x64 (MASM) z instrukcjami AVX2, 8 punktów na iterację.

Biblioteki są ładowane dynamicznie (`LoadLibrary` / `GetProcAddress`), obliczenia dzielone na 1–64 wątki, czas mierzony `QueryPerformanceCounter`, a wynik porównywany bitowo ze wzorem w C++.

## Struktura

| Folder | Zawartość |
| --- | --- |
| `GUI/` | aplikacja okienkowa: parametry, wątki, pomiar czasu, seria pomiarów do `wyniki.csv` |
| `CppDll/` | biblioteka C++ (`Distance3D.cpp`, wspólna struktura `common.h`) |
| `AsmDll/` | biblioteka asemblerowa (`Distance3D.asm`, eksport w `AsmDll.def`) |

## Kompilacja i uruchomienie

1. Otwórz `ProjektJA.slnx` w Visual Studio (zestaw narzędzi v145).
2. Wybierz konfigurację **Release** i platformę **x64**.
3. **Kompilacja → Kompiluj rozwiązanie**.
4. Uruchom `bin\x64\Release\GUI.exe` (obie biblioteki DLL trafiają do tego samego folderu).

Do pomiaru /O1 zmień w projekcie CppDll: *Właściwości → C/C++ → Optymalizacja*.
