/*
 * Plik:     common.h
 * Projekt:  Języki Asemblerowe - odległość euklidesowa w 3D (C++ vs ASM x64)
 * Autor:    Aleksandra Chodyra
 * Temat:    Obliczanie odległości między dużą liczbą par punktów w przestrzeni 3D
 * Opis:     Wspólna definicja paczki parametrów przekazywanej do funkcji
 *           Distance3D (identycznej w CppDll i AsmDll). Jeden wskaźnik zamiast
 *           ośmiu argumentów - dzięki temu ten sam układ pamięci czyta
 *           zarówno C++, jak i asembler (offsety 0,8,16,24,32,40,48,56).
 * Wersja:   1.1 (2026-12-14)
 * Historia: 0.1 - pierwszy szkic struktury
 *           1.0 - wersja z 7 wskaźnikami
 *           1.1 - pole 'rounds' (regulowana złożoność obliczeń na punkt)
 */
#pragma once

// Paczka wskaźników przekazywana do funkcji (jeden argument zamiast ośmiu).
// Układ SoA: osobna tablica dla każdej współrzędnej (ułatwia AVX2).
struct DistParams {
    const float* x1, * y1, * z1;   // punkt A  (offsety 0, 8, 16)
    const float* x2, * y2, * z2;   // punkt B  (offsety 24, 32, 40)
    float* out;                    // wynik: odległości (offset 48)
    int rounds;                    // złożoność: liczba dodatkowych rund (offset 56); 0 = zwykła odległość
    int pad;                       // dopełnienie do 64 bajtów
};
