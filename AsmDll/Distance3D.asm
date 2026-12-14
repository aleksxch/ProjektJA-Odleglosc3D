;==============================================================================
; Plik:     Distance3D.asm
; Projekt:  Jezyki Asemblerowe - odleglosc euklidesowa w 3D (C++ vs ASM x64)
; Autor:    Aleksandra Chodyra
; Temat:    Obliczanie odleglosci miedzy duza liczba par punktow w przestrzeni 3D
; Algorytm: d = sqrt( (x1-x2)^2 + (y1-y2)^2 + (z1-z2)^2 ) dla kazdej pary.
;           Dane w ukladzie SoA (osobne tablice x, y, z). Petla glowna uzywa
;           rejestrow YMM (AVX2) i liczy 8 punktow (8 x float) naraz:
;           vsubps -> vmulps -> vaddps -> vsqrtps. Pozostale 0-7 punktow
;           ("ogon") liczone sa pojedynczo instrukcjami skalarnymi (vsubss...).
;           Kolejnosc operacji identyczna jak w C++ (bez FMA), wiec wyniki
;           sa bitowo takie same jak w wersji C++.
;           Zlozonosc: po policzeniu r = sqrt(suma kwadratow) wykonywanych jest
;           'rounds' rund r = sqrt(r*r) (vmulps + vsqrtps), jak w C++.
; Wersja:   1.1 (2026-11-17)
; Historia: 0.1 - wersja skalarna
;           0.2 - petla AVX2 (8 punktow naraz) + ogon skalarny
;           1.0 - komentarze, wersja koncowa
;           1.1 - petla 'rounds' (regulowana zlozonosc)
;==============================================================================
.code

;------------------------------------------------------------------------------
; Distance3D
; Opis:    liczy odleglosci dla punktow o indeksach [start, start+count)
; Wejscie: (konwencja x64 Windows)
;            RCX = wskaznik na paczke DistParams (7 wskaznikow po 8 B + int rounds @56)
;            EDX = start  (indeks pierwszego punktu)
;            R8D = count  (liczba punktow)
; Wyjscie: p->out[start..start+count-1] zapisane; brak wartosci zwracanej
; Zmieniane rejestry: RAX, RCX, RDX, R8, R9, R10, R11, YMM0-YMM2 (volatile),
;            RBX, RSI, RDI, R12, R13 (zachowane: push na wejsciu, pop na wyjsciu)
; Zmieniane flagi: CF, ZF, SF, OF, PF, AF (przez cmp, add, inc)
;------------------------------------------------------------------------------
Distance3D PROC
    ; ---- prolog: zachowujemy rejestry niezmienne (non-volatile) ----
    push rbx                   ; RBX bedzie wskaznikiem na out - zapamietaj stara wartosc
    push rsi                   ; RSI bedzie wskaznikiem na y2
    push rdi                   ; RDI bedzie wskaznikiem na z2
    push r12                   ; R12 bedzie przechowywac 'rounds'
    push r13                   ; R13 bedzie licznikiem rund

    ; ---- wyciagamy 7 adresow tablic z paczki wskazywanej przez RCX ----
    mov rax, [rcx]             ; rax = x1 (offset 0)
    mov r9,  [rcx+8]           ; r9  = y1 (offset 8)
    mov r10, [rcx+16]          ; r10 = z1 (offset 16)
    mov r11, [rcx+24]          ; r11 = x2 (offset 24)
    mov rsi, [rcx+32]          ; rsi = y2 (offset 32)
    mov rdi, [rcx+40]          ; rdi = z2 (offset 40)
    mov rbx, [rcx+48]          ; rbx = out (offset 48)
    mov r12d, dword ptr [rcx+56] ; r12 = rounds (offset 56; zapis do R12D zeruje gorne 32 bity)

    ; ---- licznik petli i koniec zakresu ----
    mov edx, edx               ; rdx = start (zapis do EDX zeruje gorne 32 bity)
    mov r8d, r8d               ; r8  = count (zeruje gorne 32 bity)
    add r8, rdx                ; r8  = start + count = koniec zakresu (wylacznie)

    ; ---- granica petli glownej: obrot wolno zaczac, gdy zostalo >= 8 punktow ----
    lea rcx, [r8-8]            ; rcx = koniec - 8 (paczka niepotrzebna, wiec rcx wolny)

main_loop:
    cmp rdx, rcx               ; porownaj i z (koniec - 8)
    jg  tail                   ; i > koniec-8: zostalo mniej niz 8 punktow, idz do ogona

    vmovups ymm0, [rax+rdx*4]       ; ymm0 = x1[i..i+7] (8 floatow, adres niewyrownany)
    vsubps  ymm0, ymm0, [r11+rdx*4] ; ymm0 = x1 - x2 = dx (8 naraz)
    vmovups ymm1, [r9+rdx*4]        ; ymm1 = y1[i..i+7]
    vsubps  ymm1, ymm1, [rsi+rdx*4] ; ymm1 = y1 - y2 = dy
    vmovups ymm2, [r10+rdx*4]       ; ymm2 = z1[i..i+7]
    vsubps  ymm2, ymm2, [rdi+rdx*4] ; ymm2 = z1 - z2 = dz

    vmulps  ymm0, ymm0, ymm0   ; dx*dx
    vmulps  ymm1, ymm1, ymm1   ; dy*dy
    vmulps  ymm2, ymm2, ymm2   ; dz*dz
    vaddps  ymm0, ymm0, ymm1   ; dx^2 + dy^2
    vaddps  ymm0, ymm0, ymm2   ; dx^2 + dy^2 + dz^2
    vsqrtps ymm0, ymm0         ; pierwiastek z kazdej z 8 liczb

    mov  r13, r12              ; r13 = licznik rund = rounds
    test r13, r13              ; czy rounds == 0 ?
    jz   store8                ; tak: bez dodatkowych rund
round8:
    vmulps  ymm0, ymm0, ymm0   ; r*r (8 naraz)
    vsqrtps ymm0, ymm0         ; sqrt(r*r) = r (zalezny lancuch: mnozenie + pierwiastek)
    dec  r13                   ; licznik rund - 1
    jnz  round8                ; jeszcze nie koniec rund
store8:
    vmovups [rbx+rdx*4], ymm0  ; zapisz 8 wynikow do out[i..i+7]
    add     rdx, 8             ; i = i + 8
    jmp     main_loop          ; nastepny obrot petli glownej

tail:
tail_loop:
    cmp rdx, r8                ; porownaj i z koncem zakresu
    jge done                   ; i >= koniec: wszystko policzone

    vmovss xmm0, dword ptr [rax+rdx*4]       ; xmm0 = x1[i] (jeden float)
    vsubss xmm0, xmm0, dword ptr [r11+rdx*4] ; xmm0 = dx = x1[i] - x2[i]
    vmovss xmm1, dword ptr [r9+rdx*4]        ; xmm1 = y1[i]
    vsubss xmm1, xmm1, dword ptr [rsi+rdx*4] ; xmm1 = dy = y1[i] - y2[i]
    vmovss xmm2, dword ptr [r10+rdx*4]       ; xmm2 = z1[i]
    vsubss xmm2, xmm2, dword ptr [rdi+rdx*4] ; xmm2 = dz = z1[i] - z2[i]

    vmulss xmm0, xmm0, xmm0    ; dx*dx
    vmulss xmm1, xmm1, xmm1    ; dy*dy
    vmulss xmm2, xmm2, xmm2    ; dz*dz
    vaddss xmm0, xmm0, xmm1    ; dx^2 + dy^2
    vaddss xmm0, xmm0, xmm2    ; + dz^2
    vsqrtss xmm0, xmm0, xmm0   ; pierwiastek (jeden float)

    mov  r13, r12              ; r13 = licznik rund = rounds
    test r13, r13              ; czy rounds == 0 ?
    jz   store1                ; tak: bez dodatkowych rund
round1:
    vmulss  xmm0, xmm0, xmm0   ; r*r
    vsqrtss xmm0, xmm0, xmm0   ; sqrt(r*r) = r
    dec  r13                   ; licznik rund - 1
    jnz  round1                ; jeszcze nie koniec rund
store1:
    vmovss dword ptr [rbx+rdx*4], xmm0       ; out[i] = wynik
    inc rdx                    ; i = i + 1
    jmp tail_loop              ; nastepny punkt z ogona

done:
    vzeroupper                 ; czyscimy gorne polowki YMM (unikamy kar AVX<->SSE)

    ; ---- epilog: oddajemy rejestry w odwrotnej kolejnosci ----
    pop r13                    ; przywroc R13
    pop r12                    ; przywroc R12
    pop rdi                    ; przywroc RDI
    pop rsi                    ; przywroc RSI
    pop rbx                    ; przywroc RBX
    ret                        ; powrot do wywolujacego
Distance3D ENDP

END
