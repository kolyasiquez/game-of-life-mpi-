# Wyniki badań eksperymentalnych (tabele)

Wszystkie czasy to **mediana średniego czasu jednej iteracji** (czas całkowity dzielony przez liczbę iteracji, z wyłączonym zapisem PGM).

## Plansza $N = 1024 \times 1024$ (iteracje: 500, wzorzec: `random`)

- Czas wersji szeregowej ($p = 1$): **$T_1 = 1.0558$ ms/iterację** (łącznie `0.5279 s`)

| Rdzenie ($p$) | `MPI_Sendrecv` [ms/iter] | `Latency Hiding` [ms/iter] | $S_{\text{sendrecv}}(p)$ | $S_{\text{nonblocking}}(p)$ | $E_{\text{sendrecv}}(p)$ | $E_{\text{nonblocking}}(p)$ |
|---:|---:|---:|---:|---:|---:|---:|
| 2 | 0.6379 | 0.6193 | 1.655 | 1.705 | 0.828 (82.8%) | 0.852 (85.2%) |
| 4 | 0.3812 | 0.3798 | 2.769 | 2.780 | 0.692 (69.2%) | 0.695 (69.5%) |
| 8 | 0.2196 | 0.2100 | 4.807 | 5.027 | 0.601 (60.1%) | 0.628 (62.8%) |

## Plansza $N = 2048 \times 2048$ (iteracje: 500, wzorzec: `random`)

- Czas wersji szeregowej ($p = 1$): **$T_1 = 4.3799$ ms/iterację** (łącznie `2.1900 s`)

| Rdzenie ($p$) | `MPI_Sendrecv` [ms/iter] | `Latency Hiding` [ms/iter] | $S_{\text{sendrecv}}(p)$ | $S_{\text{nonblocking}}(p)$ | $E_{\text{sendrecv}}(p)$ | $E_{\text{nonblocking}}(p)$ |
|---:|---:|---:|---:|---:|---:|---:|
| 2 | 2.6317 | 2.5513 | 1.664 | 1.717 | 0.832 (83.2%) | 0.858 (85.8%) |
| 4 | 1.5224 | 1.5032 | 2.877 | 2.914 | 0.719 (71.9%) | 0.728 (72.8%) |
| 8 | 0.8478 | 0.8386 | 5.166 | 5.223 | 0.646 (64.6%) | 0.653 (65.3%) |

## Plansza $N = 4096 \times 4096$ (iteracje: 500, wzorzec: `random`)

- Czas wersji szeregowej ($p = 1$): **$T_1 = 16.6374$ ms/iterację** (łącznie `8.3187 s`)

| Rdzenie ($p$) | `MPI_Sendrecv` [ms/iter] | `Latency Hiding` [ms/iter] | $S_{\text{sendrecv}}(p)$ | $S_{\text{nonblocking}}(p)$ | $E_{\text{sendrecv}}(p)$ | $E_{\text{nonblocking}}(p)$ |
|---:|---:|---:|---:|---:|---:|---:|
| 2 | 10.7312 | 10.2008 | 1.550 | 1.631 | 0.775 (77.5%) | 0.815 (81.5%) |
| 4 | 6.2678 | 6.1963 | 2.654 | 2.685 | 0.664 (66.4%) | 0.671 (67.1%) |
| 8 | 3.4833 | 3.3791 | 4.776 | 4.924 | 0.597 (59.7%) | 0.615 (61.5%) |
