# Wyniki badań eksperymentalnych (tabele)

Wszystkie czasy to **mediana średniego czasu jednej iteracji** (czas całkowity dzielony przez liczbę iteracji, z wyłączonym zapisem PGM).

## Plansza $N = 2048 \times 2048$ (iteracje: 500, wzorzec: `random`)

- Czas wersji szeregowej ($p = 1$): **$T_1 = 1.2815$ ms/iterację** (łącznie `0.6408 s`)

| Rdzenie ($p$) | `MPI_Sendrecv` [ms/iter] | `Latency Hiding` [ms/iter] | $S_{\text{sendrecv}}(p)$ | $S_{\text{nonblocking}}(p)$ | $E_{\text{sendrecv}}(p)$ | $E_{\text{nonblocking}}(p)$ |
|---:|---:|---:|---:|---:|---:|---:|
| 8 | 0.1692 | 0.1701 | 7.572 | 7.535 | 0.946 (94.6%) | 0.942 (94.2%) |
| 16 | 0.3242 | 0.2410 | 3.953 | 5.317 | 0.247 (24.7%) | 0.332 (33.2%) |
| 24 | 0.2963 | 0.2411 | 4.325 | 5.314 | 0.180 (18.0%) | 0.221 (22.1%) |
| 32 | 0.2836 | 0.2389 | 4.519 | 5.363 | 0.141 (14.1%) | 0.168 (16.8%) |
| 48 | 0.3957 | 0.2247 | 3.239 | 5.704 | 0.067 (6.7%) | 0.119 (11.9%) |
| 64 | 0.2886 | 0.2335 | 4.440 | 5.488 | 0.069 (6.9%) | 0.086 (8.6%) |

## Plansza $N = 4096 \times 4096$ (iteracje: 500, wzorzec: `random`)

- Czas wersji szeregowej ($p = 1$): **$T_1 = 5.3348$ ms/iterację** (łącznie `2.6674 s`)

| Rdzenie ($p$) | `MPI_Sendrecv` [ms/iter] | `Latency Hiding` [ms/iter] | $S_{\text{sendrecv}}(p)$ | $S_{\text{nonblocking}}(p)$ | $E_{\text{sendrecv}}(p)$ | $E_{\text{nonblocking}}(p)$ |
|---:|---:|---:|---:|---:|---:|---:|
| 8 | 0.7033 | 0.7076 | 7.585 | 7.539 | 0.948 (94.8%) | 0.942 (94.2%) |
| 16 | 0.7459 | 0.5322 | 7.153 | 10.025 | 0.447 (44.7%) | 0.627 (62.7%) |
| 24 | 0.6024 | 0.4774 | 8.856 | 11.175 | 0.369 (36.9%) | 0.466 (46.6%) |
| 32 | 0.5465 | 0.4822 | 9.762 | 11.064 | 0.305 (30.5%) | 0.346 (34.6%) |
| 48 | 0.5265 | 0.4654 | 10.132 | 11.464 | 0.211 (21.1%) | 0.239 (23.9%) |
| 64 | 0.4915 | 0.3630 | 10.854 | 14.698 | 0.170 (17.0%) | 0.230 (23.0%) |

## Plansza $N = 8192 \times 8192$ (iteracje: 500, wzorzec: `random`)

- Czas wersji szeregowej ($p = 1$): **$T_1 = 21.3393$ ms/iterację** (łącznie `10.6697 s`)

| Rdzenie ($p$) | `MPI_Sendrecv` [ms/iter] | `Latency Hiding` [ms/iter] | $S_{\text{sendrecv}}(p)$ | $S_{\text{nonblocking}}(p)$ | $E_{\text{sendrecv}}(p)$ | $E_{\text{nonblocking}}(p)$ |
|---:|---:|---:|---:|---:|---:|---:|
| 8 | 2.8599 | 2.8338 | 7.461 | 7.530 | 0.933 (93.3%) | 0.941 (94.1%) |
| 16 | 1.7959 | 1.7404 | 11.882 | 12.261 | 0.743 (74.3%) | 0.766 (76.6%) |
| 24 | 1.3253 | 1.2598 | 16.102 | 16.939 | 0.671 (67.1%) | 0.706 (70.6%) |
| 32 | 1.1119 | 1.0364 | 19.192 | 20.591 | 0.600 (60.0%) | 0.643 (64.3%) |
| 48 | 0.8724 | 0.8338 | 24.462 | 25.592 | 0.510 (51.0%) | 0.533 (53.3%) |
| 64 | 0.7640 | 0.7143 | 27.930 | 29.873 | 0.436 (43.6%) | 0.467 (46.7%) |
