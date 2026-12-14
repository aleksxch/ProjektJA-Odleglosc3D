/*
 * Plik:     Distance3D.cpp
 * Projekt:  Języki Asemblerowe - odległość euklidesowa w 3D (C++ vs ASM x64)
 * Autor:    Aleksandra Chodyra
 * Temat:    Obliczanie odległości między dużą liczbą par punktów w przestrzeni 3D
 * Algorytm: Dla każdej pary punktów A(x1,y1,z1), B(x2,y2,z2):
 *               d = sqrt( (x1-x2)^2 + (y1-y2)^2 + (z1-z2)^2 )
 *           Wersja C++: zwykła pętla, jeden punkt na iterację (kompilator
 *           może ją sam zwektoryzować przy /O2). Funkcja liczy tylko zakres
 *           [start, start+count), więc wiele wątków może pracować na jednej
 *           tablicy bez kolizji (każdy pisze do rozłącznego fragmentu out).
 *           Złożoność: po policzeniu r = sqrt(suma kwadratów) wykonywanych jest
 *           p->rounds rund r = sqrt(r*r). Matematycznie r się nie zmienia
 *           (sqrt(r^2) = r także w float, więc wynik można sprawdzić bitowo),
 *           ale każda runda to zależne mnożenie + pierwiastek. Pozwala to
 *           zwiększyć ilość obliczeń na punkt, tak by program był ograniczony
 *           mocą obliczeniową, a nie przepustowością pamięci.
 * Wersja:   1.1 (2026-11-17)
 * Historia: 0.1 - pierwsza pętla for
 *           0.2 - paczka parametrów DistParams (wspólna z ASM)
 *           1.0 - komentarze, wersja końcowa
 *           1.1 - regulowana złożoność (rounds)
 */
#include "pch.h"
#include <cmath>
#include "common.h"

/*
 * Distance3D
 * Opis:     liczy odległości euklidesowe dla punktów o indeksach [start, start+count)
 * Wejście:  p     - paczka: wskaźniki do tablic x1,y1,z1,x2,y2,z2,out oraz rounds
 *           start - indeks pierwszego punktu do policzenia
 *           count - liczba punktów do policzenia
 * Wyjście:  p->out[start .. start+count-1] = odległości (brak wartości zwracanej)
 */
extern "C" __declspec(dllexport)
void Distance3D(const DistParams* p, int start, int count)
{
    for (int i = start; i < start + count; i++) {
        float dx = p->x1[i] - p->x2[i];                // różnica po osi X
        float dy = p->y1[i] - p->y2[i];                // różnica po osi Y
        float dz = p->z1[i] - p->z2[i];                // różnica po osi Z
        float r = sqrtf(dx * dx + dy * dy + dz * dz);   // pierwiastek z sumy kwadratów
        for (int k = 0; k < p->rounds; k++)
            r = sqrtf(r * r);                           // dodatkowa runda (nie zmienia wyniku)
        p->out[i] = r;
    }
}
