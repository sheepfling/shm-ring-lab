# IPC measurements

All columns show medians. CPU uses one core as 100%. Windows cases under 150 ms are flagged for coarse CPU timing. Peak memory is the larger worker peak. Stalls count waits for application credits.

## linux / before (5 trials per case)

| Case | Bytes | Transport | msg/s | MiB/s | RTT p50 / p95 / p99 (us) | CPU % | Peak MiB | Stalls | Time ms |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| control | 64 | pipe | 82,099 | 5.01 | 23.51 / 25.75 / 41.83 | 91.01 | 30.4 | - | 12.18 |
| control | 64 | shuttle | 1,838 | 0.11 | 1071.53 / 1079.09 / 1115.43 | 3.55 | 30.3 | - | 544.00 |
| control | 64 | shuttle-spin | 189,727 | 11.58 | 8.90 / 11.89 / 23.22 | 199.81 | 30.4 | - | 5.27 |
| control | 64 | socket | 131,813 | 8.05 | 14.62 / 21.17 / 29.45 | 123.88 | 30.4 | - | 7.59 |
| duplex | 1024 | pipe | 140,486 | 137.19 | - | 236.24 | 30.6 | 0 | 58.31 |
| duplex | 1024 | shuttle | 57,021 | 55.68 | - | 54.87 | 30.6 | 238 | 143.67 |
| duplex | 1024 | shuttle-spin | 86,550 | 84.52 | - | 255.63 | 30.6 | 520 | 94.65 |
| duplex | 1024 | socket | 437,603 | 427.35 | - | 342.06 | 30.7 | 144 | 18.72 |
| idle | 64 | pipe | - | - | - | 0.03 | 30.3 | - | 500.24 |
| idle | 64 | shuttle | - | - | - | 0.78 | 30.3 | - | 500.62 |
| idle | 64 | shuttle-spin | - | - | - | 100.01 | 30.3 | - | 500.14 |
| idle | 64 | socket | - | - | - | 0.02 | 30.3 | - | 500.21 |
| ping | 64 | pipe | 82,912 | 5.06 | 23.28 / 26.03 / 40.30 | 91.92 | 30.3 | - | 24.12 |
| ping | 64 | shuttle | 1,847 | 0.11 | 1071.87 / 1077.94 / 1110.32 | 3.48 | 30.3 | - | 1,083.06 |
| ping | 64 | shuttle-spin | 187,625 | 11.45 | 9.21 / 11.85 / 18.71 | 199.90 | 30.3 | - | 10.66 |
| ping | 64 | socket | 135,128 | 8.25 | 14.67 / 19.73 / 25.51 | 124.05 | 30.3 | - | 14.80 |
| slow | 1024 | pipe | 932 | 0.91 | - | 3.08 | 30.3 | 240 | 274.78 |
| slow | 1024 | shuttle | 931 | 0.91 | - | 3.11 | 30.3 | 240 | 274.98 |
| slow | 1024 | shuttle-spin | 931 | 0.91 | - | 3.06 | 30.3 | 240 | 274.86 |
| slow | 1024 | socket | 936 | 0.91 | - | 2.20 | 30.3 | 240 | 273.48 |
| stream | 0 | pipe | 332,828 | - | - | 176.52 | 30.4 | 3481 | 49.23 |
| stream | 0 | shuttle | 36,570 | - | - | 24.39 | 30.4 | 365 | 448.02 |
| stream | 0 | shuttle-spin | 239,774 | - | - | 185.91 | 30.4 | 1656 | 68.33 |
| stream | 0 | socket | 490,914 | - | - | 198.73 | 30.4 | 11546 | 33.37 |
| stream | 64 | pipe | 326,801 | 19.95 | - | 174.74 | 30.4 | 3380 | 50.13 |
| stream | 64 | shuttle | 37,181 | 2.27 | - | 24.95 | 30.4 | 379 | 440.66 |
| stream | 64 | shuttle-spin | 221,582 | 13.52 | - | 178.74 | 30.4 | 3045 | 73.94 |
| stream | 64 | socket | 521,435 | 31.83 | - | 198.83 | 30.4 | 11258 | 31.42 |
| stream | 1024 | pipe | 321,033 | 313.51 | - | 178.12 | 34.8 | 0 | 25.52 |
| stream | 1024 | shuttle | 35,508 | 34.68 | - | 24.35 | 34.8 | 196 | 230.71 |
| stream | 1024 | shuttle-spin | 225,744 | 220.45 | - | 182.13 | 34.8 | 1466 | 36.29 |
| stream | 1024 | socket | 467,315 | 456.36 | - | 197.44 | 34.7 | 4844 | 17.53 |
| stream | 65536 | pipe | 17,628 | 1,101.72 | - | 135.53 | 58.5 | 0 | 29.05 |
| stream | 65536 | shuttle | 21,009 | 1,313.07 | - | 36.38 | 62.6 | 18 | 24.37 |
| stream | 65536 | shuttle-spin | 75,658 | 4,728.61 | - | 169.07 | 62.6 | 206 | 6.77 |
| stream | 65536 | socket | 82,914 | 5,182.12 | - | 192.35 | 58.5 | 0 | 6.18 |
| stream | 1048576 | pipe | 792 | 792.07 | - | 107.15 | 62.2 | 0 | 40.40 |
| stream | 1048576 | shuttle | 1,007 | 1,006.81 | - | 103.65 | 69.5 | 5 | 31.78 |
| stream | 1048576 | shuttle-spin | 1,050 | 1,049.62 | - | 136.77 | 69.5 | 24 | 30.49 |
| stream | 1048576 | socket | 1,460 | 1,459.58 | - | 123.27 | 61.4 | 0 | 21.92 |

## linux / after (5 trials per case)

Spin budget 50 us, poll interval 0 us (zero selects notifications).

| Case | Bytes | Transport | msg/s | MiB/s | RTT p50 / p95 / p99 (us) | CPU % | Peak MiB | Stalls | Time ms |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| control | 64 | pipe | 82,385 | 5.03 | 23.36 / 26.53 / 40.67 | 92.06 | 28.2 | - | 12.14 |
| control | 64 | shuttle | 145,286 | 8.87 | 14.03 / 18.33 / 27.68 | 199.88 | 28.0 | - | 6.88 |
| control | 64 | shuttle-spin | 190,169 | 11.61 | 8.96 / 11.91 / 23.55 | 199.83 | 28.2 | - | 5.26 |
| control | 64 | socket | 131,836 | 8.05 | 14.78 / 20.67 / 26.67 | 124.93 | 28.2 | - | 7.59 |
| duplex | 1024 | pipe | 156,793 | 153.12 | - | 243.83 | 30.7 | 0 | 52.25 |
| duplex | 1024 | shuttle | 89,803 | 87.70 | - | 195.96 | 30.6 | 2664 | 91.22 |
| duplex | 1024 | shuttle-spin | 63,460 | 61.97 | - | 279.41 | 30.6 | 210 | 129.09 |
| duplex | 1024 | socket | 382,742 | 373.77 | - | 325.19 | 30.6 | 319 | 21.40 |
| idle | 64 | pipe | - | - | - | 0.03 | 27.9 | - | 500.23 |
| idle | 64 | shuttle | - | - | - | 0.05 | 27.9 | - | 500.26 |
| idle | 64 | shuttle-spin | - | - | - | 99.99 | 27.9 | - | 500.16 |
| idle | 64 | socket | - | - | - | 0.02 | 27.9 | - | 500.20 |
| ping | 64 | pipe | 82,567 | 5.04 | 23.34 / 26.30 / 42.44 | 91.50 | 27.9 | - | 24.22 |
| ping | 64 | shuttle | 167,121 | 10.20 | 11.01 / 16.65 / 24.07 | 199.93 | 27.8 | - | 11.97 |
| ping | 64 | shuttle-spin | 185,198 | 11.30 | 11.16 / 12.03 / 20.03 | 199.91 | 27.9 | - | 10.80 |
| ping | 64 | socket | 131,519 | 8.03 | 14.54 / 20.79 / 29.04 | 124.85 | 27.8 | - | 15.21 |
| slow | 1024 | pipe | 935 | 0.91 | - | 2.39 | 28.0 | 240 | 273.81 |
| slow | 1024 | shuttle | 931 | 0.91 | - | 3.29 | 28.0 | 240 | 275.04 |
| slow | 1024 | shuttle-spin | 928 | 0.91 | - | 3.72 | 28.0 | 240 | 275.77 |
| slow | 1024 | socket | 935 | 0.91 | - | 2.32 | 28.0 | 240 | 273.85 |
| stream | 0 | pipe | 333,548 | - | - | 176.88 | 28.2 | 3548 | 49.12 |
| stream | 0 | shuttle | 294,177 | - | - | 194.04 | 28.2 | 2812 | 55.69 |
| stream | 0 | shuttle-spin | 226,799 | - | - | 185.35 | 28.2 | 1971 | 72.24 |
| stream | 0 | socket | 510,608 | - | - | 199.02 | 28.2 | 11369 | 32.09 |
| stream | 64 | pipe | 329,103 | 20.09 | - | 175.88 | 28.3 | 3454 | 49.78 |
| stream | 64 | shuttle | 279,625 | 17.07 | - | 193.92 | 28.3 | 4488 | 58.59 |
| stream | 64 | shuttle-spin | 229,035 | 13.98 | - | 179.73 | 28.3 | 2927 | 71.54 |
| stream | 64 | socket | 513,876 | 31.36 | - | 198.98 | 28.2 | 12052 | 31.88 |
| stream | 1024 | pipe | 322,052 | 314.50 | - | 179.30 | 34.7 | 0 | 25.44 |
| stream | 1024 | shuttle | 270,398 | 264.06 | - | 193.80 | 34.8 | 1698 | 30.30 |
| stream | 1024 | shuttle-spin | 221,554 | 216.36 | - | 180.08 | 34.8 | 1405 | 36.98 |
| stream | 1024 | socket | 471,764 | 460.71 | - | 197.46 | 34.8 | 4744 | 17.36 |
| stream | 65536 | pipe | 38,820 | 2,426.27 | - | 175.37 | 58.6 | 0 | 13.19 |
| stream | 65536 | shuttle | 75,692 | 4,730.72 | - | 168.55 | 62.5 | 211 | 6.76 |
| stream | 65536 | shuttle-spin | 73,202 | 4,575.11 | - | 168.33 | 62.5 | 214 | 6.99 |
| stream | 65536 | socket | 82,254 | 5,140.90 | - | 192.92 | 58.5 | 0 | 6.22 |
| stream | 1048576 | pipe | 806 | 806.32 | - | 107.85 | 62.3 | 0 | 39.69 |
| stream | 1048576 | shuttle | 985 | 985.18 | - | 103.94 | 69.5 | 4 | 32.48 |
| stream | 1048576 | shuttle-spin | 1,011 | 1,011.26 | - | 137.40 | 69.6 | 24 | 31.64 |
| stream | 1048576 | socket | 1,518 | 1,518.17 | - | 124.16 | 61.5 | 0 | 21.08 |

## windows / before (5 trials per case)

| Case | Bytes | Transport | msg/s | MiB/s | RTT p50 / p95 / p99 (us) | CPU % | Peak MiB | Stalls | Time ms |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| control | 64 | pipe | 69,396 | 4.24 | 27.00 / 38.40 / 54.20 | 108.43 (low resolution) | 24.5 | - | 14.41 |
| control | 64 | shuttle | 95 | 0.01 | 16005.50 / 31743.30 / 31877.40 | 0.30 | 24.4 | - | 10,554.88 |
| control | 64 | shuttle-spin | 231,771 | 14.15 | 7.30 / 10.40 / 17.70 | 0.00 (low resolution) | 24.5 | - | 4.31 |
| control | 64 | socket | 72,662 | 4.43 | 25.90 / 32.70 / 49.80 | 91.89 (low resolution) | 24.7 | - | 13.76 |
| duplex | 1024 | pipe | 57,192 | 55.85 | - | 207.26 (low resolution) | 28.7 | 0 | 143.24 |
| duplex | 1024 | shuttle | 71,801 | 70.12 | - | 136.95 (low resolution) | 28.8 | 3588 | 114.09 |
| duplex | 1024 | shuttle-spin | 75,617 | 73.84 | - | 220.26 (low resolution) | 28.9 | 28 | 108.34 |
| duplex | 1024 | socket | 199,193 | 194.52 | - | 242.83 (low resolution) | 28.9 | 0 | 41.13 |
| idle | 64 | pipe | - | - | - | 0.00 | 24.4 | - | 500.51 |
| idle | 64 | shuttle | - | - | - | 0.00 | 24.4 | - | 505.42 |
| idle | 64 | shuttle-spin | - | - | - | 99.93 | 24.4 | - | 500.37 |
| idle | 64 | socket | - | - | - | 0.00 | 24.6 | - | 500.41 |
| ping | 64 | pipe | 70,553 | 4.31 | 27.00 / 34.60 / 51.20 | 86.88 (low resolution) | 24.6 | - | 28.35 |
| ping | 64 | shuttle | 96 | 0.01 | 15990.30 / 31732.80 / 31907.10 | 0.30 | 24.7 | - | 20,866.76 |
| ping | 64 | shuttle-spin | 228,917 | 13.97 | 8.80 / 10.60 / 18.20 | 196.11 (low resolution) | 24.6 | - | 8.74 |
| ping | 64 | socket | 74,437 | 4.54 | 25.80 / 31.30 / 43.50 | 102.95 (low resolution) | 24.9 | - | 26.87 |
| slow | 1024 | pipe | 648 | 0.63 | - | 0.00 | 24.7 | 0 | 394.85 |
| slow | 1024 | shuttle | 653 | 0.64 | - | 0.00 | 24.7 | 240 | 392.18 |
| slow | 1024 | shuttle-spin | 654 | 0.64 | - | 0.00 | 24.7 | 240 | 391.41 |
| slow | 1024 | socket | 651 | 0.64 | - | 0.00 | 25.0 | 240 | 393.39 |
| stream | 0 | pipe | 268,677 | - | - | 204.98 (low resolution) | 24.5 | 0 | 60.98 |
| stream | 0 | shuttle | 218,900 | - | - | 147.75 (low resolution) | 24.5 | 259 | 74.85 |
| stream | 0 | shuttle-spin | 311,801 | - | - | 176.46 (low resolution) | 24.5 | 435 | 52.55 |
| stream | 0 | socket | 136,524 | - | - | 143.03 (low resolution) | 24.8 | 0 | 120.01 |
| stream | 64 | pipe | 275,612 | 16.82 | - | 198.77 (low resolution) | 26.3 | 0 | 59.45 |
| stream | 64 | shuttle | 204,099 | 12.46 | - | 157.31 (low resolution) | 26.3 | 473 | 80.27 |
| stream | 64 | shuttle-spin | 303,959 | 18.55 | - | 184.29 (low resolution) | 26.3 | 443 | 53.90 |
| stream | 64 | socket | 138,536 | 8.46 | - | 143.65 (low resolution) | 26.6 | 0 | 118.27 |
| stream | 1024 | pipe | 73,857 | 72.13 | - | 164.12 (low resolution) | 33.0 | 0 | 110.92 |
| stream | 1024 | shuttle | 135,283 | 132.11 | - | 129.02 (low resolution) | 33.0 | 362 | 60.55 |
| stream | 1024 | shuttle-spin | 262,104 | 255.96 | - | 201.57 (low resolution) | 33.0 | 385 | 31.25 |
| stream | 1024 | socket | 136,251 | 133.06 | - | 159.41 (low resolution) | 33.3 | 0 | 60.12 |
| stream | 65536 | pipe | 23,353 | 1,459.54 | - | 140.99 (low resolution) | 56.5 | 0 | 21.92 |
| stream | 65536 | shuttle | 42,070 | 2,629.35 | - | 0.00 (low resolution) | 60.5 | 20 | 12.17 |
| stream | 65536 | shuttle-spin | 50,716 | 3,169.76 | - | 300.56 (low resolution) | 60.5 | 364 | 10.10 |
| stream | 65536 | socket | 63,500 | 3,968.75 | - | 0.00 (low resolution) | 56.8 | 0 | 8.06 |
| stream | 1048576 | pipe | 1,897 | 1,897.47 | - | 92.88 (low resolution) | 58.9 | 0 | 16.86 |
| stream | 1048576 | shuttle | 1,411 | 1,410.86 | - | 69.58 (low resolution) | 67.0 | 19 | 22.68 |
| stream | 1048576 | shuttle-spin | 1,563 | 1,563.05 | - | 152.64 (low resolution) | 66.9 | 21 | 20.47 |
| stream | 1048576 | socket | 763 | 762.82 | - | 37.25 (low resolution) | 59.2 | 0 | 41.95 |

## windows / after (5 trials per case)

Spin budget 50 us, poll interval 0 us (zero selects notifications).

| Case | Bytes | Transport | msg/s | MiB/s | RTT p50 / p95 / p99 (us) | CPU % | Peak MiB | Stalls | Time ms |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| control | 64 | pipe | 69,922 | 4.27 | 27.20 / 36.50 / 52.20 | 107.69 (low resolution) | 24.5 | - | 14.30 |
| control | 64 | shuttle | 79,074 | 4.83 | 22.90 / 46.90 / 57.70 | 125.78 (low resolution) | 24.5 | - | 12.65 |
| control | 64 | shuttle-spin | 239,619 | 14.63 | 7.20 / 9.60 / 15.80 | 0.00 (low resolution) | 24.4 | - | 4.17 |
| control | 64 | socket | 71,235 | 4.35 | 26.00 / 36.00 / 55.10 | 110.63 (low resolution) | 24.8 | - | 14.04 |
| duplex | 1024 | pipe | 62,946 | 61.47 | - | 217.99 (low resolution) | 28.7 | 0 | 130.14 |
| duplex | 1024 | shuttle | 79,255 | 77.40 | - | 148.44 (low resolution) | 28.9 | 3661 | 103.36 |
| duplex | 1024 | shuttle-spin | 78,250 | 76.42 | - | 220.99 (low resolution) | 28.8 | 28 | 104.69 |
| duplex | 1024 | socket | 179,235 | 175.03 | - | 212.59 (low resolution) | 28.9 | 90 | 45.71 |
| idle | 64 | pipe | - | - | - | 0.00 | 24.3 | - | 500.55 |
| idle | 64 | shuttle | - | - | - | 0.00 | 24.4 | - | 500.43 |
| idle | 64 | shuttle-spin | - | - | - | 99.92 | 24.3 | - | 500.32 |
| idle | 64 | socket | - | - | - | 0.00 | 24.6 | - | 500.42 |
| ping | 64 | pipe | 70,753 | 4.32 | 26.90 / 33.30 / 55.60 | 110.77 (low resolution) | 24.6 | - | 28.27 |
| ping | 64 | shuttle | 80,480 | 4.91 | 21.20 / 46.60 / 59.10 | 125.75 (low resolution) | 24.6 | - | 24.85 |
| ping | 64 | shuttle-spin | 231,924 | 14.16 | 7.30 / 9.80 / 14.20 | 0.00 (low resolution) | 24.6 | - | 8.62 |
| ping | 64 | socket | 74,484 | 4.55 | 25.70 / 30.70 / 46.70 | 112.94 (low resolution) | 24.8 | - | 26.85 |
| slow | 1024 | pipe | 648 | 0.63 | - | 3.99 | 24.6 | 0 | 395.27 |
| slow | 1024 | shuttle | 653 | 0.64 | - | 0.00 | 24.7 | 240 | 392.18 |
| slow | 1024 | shuttle-spin | 652 | 0.64 | - | 0.00 | 24.7 | 240 | 392.62 |
| slow | 1024 | socket | 653 | 0.64 | - | 0.00 | 24.9 | 240 | 392.00 |
| stream | 0 | pipe | 281,301 | - | - | 183.73 (low resolution) | 24.5 | 0 | 58.24 |
| stream | 0 | shuttle | 237,421 | - | - | 159.43 (low resolution) | 24.5 | 223 | 69.01 |
| stream | 0 | shuttle-spin | 302,297 | - | - | 175.50 (low resolution) | 24.6 | 533 | 54.20 |
| stream | 0 | socket | 137,200 | - | - | 144.97 (low resolution) | 24.8 | 0 | 119.42 |
| stream | 64 | pipe | 275,978 | 16.84 | - | 184.24 (low resolution) | 26.3 | 0 | 59.37 |
| stream | 64 | shuttle | 216,733 | 13.23 | - | 165.35 (low resolution) | 26.3 | 369 | 75.60 |
| stream | 64 | shuttle-spin | 298,192 | 18.20 | - | 204.47 (low resolution) | 26.3 | 518 | 54.94 |
| stream | 64 | socket | 138,395 | 8.45 | - | 144.56 (low resolution) | 26.6 | 0 | 118.39 |
| stream | 1024 | pipe | 73,402 | 71.68 | - | 155.98 (low resolution) | 33.1 | 0 | 111.60 |
| stream | 1024 | shuttle | 187,634 | 183.24 | - | 178.94 (low resolution) | 33.1 | 272 | 43.66 |
| stream | 1024 | shuttle-spin | 266,383 | 260.14 | - | 149.20 (low resolution) | 33.1 | 359 | 30.75 |
| stream | 1024 | socket | 128,189 | 125.18 | - | 144.49 (low resolution) | 33.3 | 0 | 63.91 |
| stream | 65536 | pipe | 23,551 | 1,471.91 | - | 71.18 (low resolution) | 56.6 | 0 | 21.74 |
| stream | 65536 | shuttle | 42,421 | 2,651.31 | - | 231.56 (low resolution) | 60.5 | 273 | 12.07 |
| stream | 65536 | shuttle-spin | 49,171 | 3,073.17 | - | 300.11 (low resolution) | 60.5 | 361 | 10.41 |
| stream | 65536 | socket | 61,032 | 3,814.52 | - | 188.14 (low resolution) | 56.8 | 0 | 8.39 |
| stream | 1048576 | pipe | 1,891 | 1,890.88 | - | 93.82 (low resolution) | 58.9 | 0 | 16.92 |
| stream | 1048576 | shuttle | 1,589 | 1,588.78 | - | 77.96 (low resolution) | 67.0 | 17 | 20.14 |
| stream | 1048576 | shuttle-spin | 1,584 | 1,584.20 | - | 156.57 (low resolution) | 66.9 | 18 | 20.20 |
| stream | 1048576 | socket | 2,085 | 2,084.50 | - | 101.78 (low resolution) | 59.2 | 0 | 15.35 |

## macos / before (5 trials per case)

| Case | Bytes | Transport | msg/s | MiB/s | RTT p50 / p95 / p99 (us) | CPU % | Peak MiB | Stalls | Time ms |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| control | 64 | pipe | 19,421 | 1.19 | 97.99 / 119.77 / 174.78 | 97.91 | 20.0 | - | 51.49 |
| control | 64 | shuttle | 807 | 0.05 | 2335.49 / 4701.70 / 6421.46 | 12.77 | 20.2 | - | 1,239.24 |
| control | 64 | shuttle-spin | 44,199 | 2.70 | 39.48 / 63.45 / 78.83 | 198.18 | 20.0 | - | 22.63 |
| control | 64 | socket | 23,852 | 1.46 | 81.49 / 100.39 / 143.80 | 99.28 | 19.8 | - | 41.93 |
| duplex | 1024 | pipe | 58,423 | 57.05 | - | 240.97 | 25.8 | 105 | 140.22 |
| duplex | 1024 | shuttle | 19,380 | 18.93 | - | 83.62 | 25.7 | 249 | 422.71 |
| duplex | 1024 | shuttle-spin | 40,413 | 39.47 | - | 276.70 | 26.1 | 128 | 202.71 |
| duplex | 1024 | socket | 81,358 | 79.45 | - | 194.89 | 26.0 | 0 | 100.69 |
| idle | 64 | pipe | - | - | - | 0.04 | 20.1 | - | 539.47 |
| idle | 64 | shuttle | - | - | - | 3.43 | 20.0 | - | 508.19 |
| idle | 64 | shuttle-spin | - | - | - | 99.65 | 20.1 | - | 533.24 |
| idle | 64 | socket | - | - | - | 0.03 | 19.8 | - | 552.46 |
| ping | 64 | pipe | 16,623 | 1.01 | 116.14 / 149.18 / 192.46 | 100.56 | 19.9 | - | 120.31 |
| ping | 64 | shuttle | 706 | 0.04 | 2480.30 / 5746.87 / 8491.56 | 12.91 | 19.9 | - | 2,832.70 |
| ping | 64 | shuttle-spin | 45,189 | 2.76 | 36.65 / 59.72 / 90.59 | 196.88 | 20.2 | - | 44.26 |
| ping | 64 | socket | 19,364 | 1.18 | 99.54 / 124.88 / 165.59 | 100.43 | 19.8 | - | 103.28 |
| slow | 1024 | pipe | 454 | 0.44 | - | 9.36 | 20.4 | 240 | 564.03 |
| slow | 1024 | shuttle | 475 | 0.46 | - | 12.01 | 20.3 | 240 | 539.38 |
| slow | 1024 | shuttle-spin | 524 | 0.51 | - | 10.90 | 20.3 | 240 | 488.24 |
| slow | 1024 | socket | 497 | 0.49 | - | 7.92 | 20.1 | 0 | 515.46 |
| stream | 0 | pipe | 81,394 | - | - | 133.19 | 20.1 | 479 | 201.29 |
| stream | 0 | shuttle | 12,705 | - | - | 41.17 | 19.9 | 442 | 1,289.53 |
| stream | 0 | shuttle-spin | 68,100 | - | - | 187.81 | 20.2 | 427 | 240.59 |
| stream | 0 | socket | 202,469 | - | - | 179.24 | 20.2 | 944 | 80.92 |
| stream | 64 | pipe | 85,933 | 5.24 | - | 150.10 | 21.9 | 622 | 190.66 |
| stream | 64 | shuttle | 12,865 | 0.79 | - | 44.86 | 22.1 | 425 | 1,273.49 |
| stream | 64 | shuttle-spin | 47,069 | 2.87 | - | 152.25 | 21.9 | 357 | 348.08 |
| stream | 64 | socket | 181,028 | 11.05 | - | 178.56 | 22.0 | 1649 | 90.51 |
| stream | 1024 | pipe | 93,929 | 91.73 | - | 172.08 | 31.7 | 47 | 87.21 |
| stream | 1024 | shuttle | 10,876 | 10.62 | - | 41.53 | 32.2 | 243 | 753.23 |
| stream | 1024 | shuttle-spin | 58,505 | 57.13 | - | 178.80 | 32.0 | 301 | 140.02 |
| stream | 1024 | socket | 82,244 | 80.32 | - | 123.82 | 31.9 | 0 | 99.61 |
| stream | 65536 | pipe | 7,461 | 466.33 | - | 114.39 | 54.0 | 0 | 68.62 |
| stream | 65536 | shuttle | 8,649 | 540.58 | - | 64.71 | 58.1 | 11 | 59.20 |
| stream | 65536 | shuttle-spin | 19,998 | 1,249.89 | - | 163.72 | 57.6 | 27 | 25.60 |
| stream | 65536 | socket | 1,705 | 106.55 | - | 97.56 | 54.1 | 0 | 300.33 |
| stream | 1048576 | pipe | 338 | 337.59 | - | 116.18 | 56.1 | 0 | 94.79 |
| stream | 1048576 | shuttle | 1,194 | 1,193.53 | - | 77.63 | 63.1 | 3 | 26.81 |
| stream | 1048576 | shuttle-spin | 2,711 | 2,711.40 | - | 170.38 | 63.1 | 12 | 11.80 |
| stream | 1048576 | socket | 102 | 102.31 | - | 98.91 | 57.4 | 0 | 312.78 |

## macos / after (5 trials per case)

Spin budget 50 us, poll interval 0 us (zero selects notifications).

| Case | Bytes | Transport | msg/s | MiB/s | RTT p50 / p95 / p99 (us) | CPU % | Peak MiB | Stalls | Time ms |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| control | 64 | pipe | 16,243 | 0.99 | 116.32 / 153.81 / 193.61 | 100.67 | 20.1 | - | 61.57 |
| control | 64 | shuttle | 50,337 | 3.07 | 30.60 / 80.76 / 172.97 | 192.57 | 19.9 | - | 19.87 |
| control | 64 | shuttle-spin | 48,997 | 2.99 | 36.30 / 55.48 / 93.53 | 198.63 | 19.9 | - | 20.41 |
| control | 64 | socket | 18,384 | 1.12 | 103.12 / 130.96 / 149.68 | 100.59 | 20.1 | - | 54.39 |
| duplex | 1024 | pipe | 59,720 | 58.32 | - | 247.65 | 25.7 | 78 | 137.17 |
| duplex | 1024 | shuttle | 43,437 | 42.42 | - | 245.15 | 25.9 | 284 | 188.60 |
| duplex | 1024 | shuttle-spin | 40,316 | 39.37 | - | 271.33 | 25.9 | 70 | 203.19 |
| duplex | 1024 | socket | 78,237 | 76.40 | - | 221.12 | 25.6 | 0 | 104.71 |
| idle | 64 | pipe | - | - | - | 0.04 | 19.8 | - | 620.26 |
| idle | 64 | shuttle | - | - | - | 0.06 | 20.0 | - | 563.94 |
| idle | 64 | shuttle-spin | - | - | - | 99.69 | 19.9 | - | 552.37 |
| idle | 64 | socket | - | - | - | 0.04 | 19.8 | - | 526.53 |
| ping | 64 | pipe | 16,788 | 1.02 | 115.27 / 139.16 / 198.19 | 100.69 | 20.3 | - | 119.14 |
| ping | 64 | shuttle | 46,386 | 2.83 | 34.69 / 96.57 / 192.71 | 192.18 | 20.1 | - | 43.12 |
| ping | 64 | shuttle-spin | 48,330 | 2.95 | 38.15 / 59.03 / 113.82 | 199.47 | 20.0 | - | 41.38 |
| ping | 64 | socket | 18,706 | 1.14 | 99.64 / 137.39 / 176.85 | 101.26 | 19.8 | - | 106.92 |
| slow | 1024 | pipe | 196 | 0.19 | - | 3.85 | 20.0 | 240 | 1,307.32 |
| slow | 1024 | shuttle | 250 | 0.24 | - | 6.13 | 20.2 | 240 | 1,023.20 |
| slow | 1024 | shuttle-spin | 236 | 0.23 | - | 7.01 | 20.2 | 240 | 1,084.24 |
| slow | 1024 | socket | 289 | 0.28 | - | 4.52 | 20.3 | 0 | 884.87 |
| stream | 0 | pipe | 114,320 | - | - | 171.04 | 19.8 | 741 | 143.32 |
| stream | 0 | shuttle | 68,237 | - | - | 186.12 | 19.8 | 558 | 240.10 |
| stream | 0 | shuttle-spin | 77,963 | - | - | 191.18 | 19.9 | 647 | 210.15 |
| stream | 0 | socket | 243,477 | - | - | 192.25 | 19.8 | 1276 | 67.29 |
| stream | 64 | pipe | 111,193 | 6.79 | - | 176.26 | 21.8 | 1059 | 147.35 |
| stream | 64 | shuttle | 80,720 | 4.93 | - | 190.20 | 21.7 | 1331 | 202.97 |
| stream | 64 | shuttle-spin | 71,844 | 4.39 | - | 191.43 | 21.6 | 918 | 228.05 |
| stream | 64 | socket | 257,140 | 15.69 | - | 193.59 | 21.7 | 2993 | 63.72 |
| stream | 1024 | pipe | 93,028 | 90.85 | - | 171.63 | 31.6 | 49 | 88.06 |
| stream | 1024 | shuttle | 65,962 | 64.42 | - | 168.93 | 31.4 | 643 | 124.19 |
| stream | 1024 | shuttle-spin | 74,305 | 72.56 | - | 191.93 | 32.2 | 547 | 110.25 |
| stream | 1024 | socket | 114,490 | 111.81 | - | 150.35 | 31.7 | 0 | 71.55 |
| stream | 65536 | pipe | 7,709 | 481.82 | - | 120.83 | 53.8 | 0 | 66.41 |
| stream | 65536 | shuttle | 23,524 | 1,470.27 | - | 151.75 | 58.1 | 129 | 21.76 |
| stream | 65536 | shuttle-spin | 26,231 | 1,639.41 | - | 178.92 | 57.7 | 90 | 19.52 |
| stream | 65536 | socket | 1,882 | 117.61 | - | 101.22 | 53.8 | 0 | 272.09 |
| stream | 1048576 | pipe | 339 | 339.20 | - | 115.89 | 55.7 | 0 | 94.34 |
| stream | 1048576 | shuttle | 486 | 486.20 | - | 40.49 | 63.1 | 5 | 65.82 |
| stream | 1048576 | shuttle-spin | 2,674 | 2,673.64 | - | 169.46 | 62.8 | 18 | 11.97 |
| stream | 1048576 | socket | 109 | 109.33 | - | 101.96 | 57.4 | 0 | 292.69 |

## local-windows (5 trials per case)

| Case | Bytes | Transport | msg/s | MiB/s | RTT p50 / p95 / p99 (us) | CPU % | Peak MiB | Stalls | Time ms |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| control | 64 | pipe | 80,203 | 4.90 | 23.20 / 51.30 / 73.20 | 125.32 (low resolution) | 26.5 | - | 12.47 |
| control | 64 | shuttle | 64 | 0.00 | 31518.50 / 32081.20 / 32217.70 | 0.20 | 26.5 | - | 15,568.52 |
| control | 64 | shuttle-spin | 245,417 | 14.98 | 7.10 / 10.50 / 16.70 | 0.00 (low resolution) | 26.5 | - | 4.07 |
| control | 64 | socket | 83,141 | 5.07 | 18.40 / 53.40 / 76.80 | 108.09 (low resolution) | 26.8 | - | 12.03 |
| duplex | 1024 | pipe | 79,053 | 77.20 | - | 239.50 (low resolution) | 30.8 | 0 | 103.63 |
| duplex | 1024 | shuttle | 130,748 | 127.68 | - | 160.52 (low resolution) | 31.0 | 328 | 62.65 |
| duplex | 1024 | shuttle-spin | 180,080 | 175.86 | - | 250.28 (low resolution) | 30.9 | 32 | 45.49 |
| duplex | 1024 | socket | 205,242 | 200.43 | - | 298.76 (low resolution) | 31.1 | 0 | 39.91 |
| idle | 64 | pipe | - | - | - | 0.00 | 26.4 | - | 500.37 |
| idle | 64 | shuttle | - | - | - | 0.00 | 26.4 | - | 504.33 |
| idle | 64 | shuttle-spin | - | - | - | 99.92 | 26.4 | - | 500.41 |
| idle | 64 | socket | - | - | - | 0.00 | 26.8 | - | 500.49 |
| ping | 64 | pipe | 76,115 | 4.65 | 20.90 / 58.00 / 76.80 | 118.93 (low resolution) | 26.6 | - | 26.28 |
| ping | 64 | shuttle | 64 | 0.00 | 31505.40 / 32077.20 / 32199.70 | 0.85 | 26.7 | - | 31,108.44 |
| ping | 64 | shuttle-spin | 252,461 | 15.41 | 6.90 / 9.20 / 11.20 | 370.18 (low resolution) | 26.6 | - | 7.92 |
| ping | 64 | socket | 81,265 | 4.96 | 17.60 / 54.10 / 74.90 | 122.57 (low resolution) | 26.9 | - | 24.61 |
| slow | 1024 | pipe | 642 | 0.63 | - | 7.84 | 26.7 | 0 | 398.70 |
| slow | 1024 | shuttle | 645 | 0.63 | - | 3.90 | 26.7 | 240 | 396.63 |
| slow | 1024 | shuttle-spin | 646 | 0.63 | - | 0.00 | 26.7 | 240 | 396.28 |
| slow | 1024 | socket | 649 | 0.63 | - | 3.96 | 27.0 | 240 | 394.70 |
| stream | 0 | pipe | 254,141 | - | - | 193.89 (low resolution) | 26.6 | 25 | 64.47 |
| stream | 0 | shuttle | 137,099 | - | - | 115.28 (low resolution) | 26.6 | 342 | 119.50 |
| stream | 0 | shuttle-spin | 321,994 | - | - | 189.69 (low resolution) | 26.6 | 247 | 50.88 |
| stream | 0 | socket | 152,991 | - | - | 155.61 (low resolution) | 26.9 | 0 | 107.09 |
| stream | 64 | pipe | 269,294 | 16.44 | - | 199.34 (low resolution) | 28.4 | 13 | 60.84 |
| stream | 64 | shuttle | 134,179 | 8.19 | - | 115.17 (low resolution) | 28.4 | 503 | 122.11 |
| stream | 64 | shuttle-spin | 328,059 | 20.02 | - | 200.00 (low resolution) | 28.3 | 142 | 49.94 |
| stream | 64 | socket | 151,497 | 9.25 | - | 150.15 (low resolution) | 28.7 | 0 | 108.15 |
| stream | 1024 | pipe | 99,974 | 97.63 | - | 190.69 (low resolution) | 35.1 | 0 | 81.94 |
| stream | 1024 | shuttle | 112,560 | 109.92 | - | 109.70 (low resolution) | 35.1 | 375 | 72.78 |
| stream | 1024 | shuttle-spin | 287,540 | 280.80 | - | 203.48 (low resolution) | 35.0 | 226 | 28.49 |
| stream | 1024 | socket | 149,902 | 146.39 | - | 145.76 (low resolution) | 35.3 | 0 | 54.65 |
| stream | 65536 | pipe | 24,927 | 1,557.97 | - | 83.90 (low resolution) | 58.6 | 0 | 20.54 |
| stream | 65536 | shuttle | 24,124 | 1,507.74 | - | 0.00 (low resolution) | 62.6 | 107 | 21.22 |
| stream | 65536 | shuttle-spin | 89,548 | 5,596.75 | - | 0.00 (low resolution) | 62.6 | 125 | 5.72 |
| stream | 65536 | socket | 49,469 | 3,091.82 | - | 150.97 (low resolution) | 58.8 | 0 | 10.35 |
| stream | 1048576 | pipe | 2,145 | 2,144.73 | - | 113.11 (low resolution) | 60.8 | 0 | 14.92 |
| stream | 1048576 | shuttle | 1,384 | 1,383.84 | - | 86.35 (low resolution) | 69.0 | 24 | 23.12 |
| stream | 1048576 | shuttle-spin | 2,251 | 2,251.41 | - | 106.75 (low resolution) | 69.0 | 23 | 14.21 |
| stream | 1048576 | socket | 2,408 | 2,407.72 | - | 124.86 (low resolution) | 61.1 | 0 | 13.29 |

## local-windows / after (5 trials per case)

Spin budget 50 us, poll interval 0 us (zero selects notifications).

| Case | Bytes | Transport | msg/s | MiB/s | RTT p50 / p95 / p99 (us) | CPU % | Peak MiB | Stalls | Time ms |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| control | 64 | pipe | 79,622 | 4.86 | 17.90 / 57.30 / 70.80 | 124.41 (low resolution) | 26.5 | - | 12.56 |
| control | 64 | shuttle | 68,105 | 4.16 | 27.10 / 53.70 / 76.00 | 106.41 (low resolution) | 26.5 | - | 14.68 |
| control | 64 | shuttle-spin | 281,318 | 17.17 | 6.00 / 7.30 / 16.10 | 0.00 (low resolution) | 26.5 | - | 3.55 |
| control | 64 | socket | 69,337 | 4.23 | 24.80 / 52.50 / 77.20 | 108.34 (low resolution) | 26.8 | - | 14.42 |
| duplex | 1024 | pipe | 94,108 | 91.90 | - | 251.30 (low resolution) | 30.8 | 0 | 87.05 |
| duplex | 1024 | shuttle | 184,909 | 180.58 | - | 206.23 (low resolution) | 31.0 | 239 | 44.30 |
| duplex | 1024 | shuttle-spin | 206,457 | 201.62 | - | 179.95 (low resolution) | 30.9 | 7 | 39.68 |
| duplex | 1024 | socket | 215,269 | 210.22 | - | 250.76 (low resolution) | 31.1 | 1 | 38.05 |
| idle | 64 | pipe | - | - | - | 0.00 | 26.5 | - | 500.32 |
| idle | 64 | shuttle | - | - | - | 0.00 | 26.5 | - | 500.37 |
| idle | 64 | shuttle-spin | - | - | - | 99.89 | 26.4 | - | 500.34 |
| idle | 64 | socket | - | - | - | 0.00 | 26.7 | - | 500.41 |
| ping | 64 | pipe | 82,604 | 5.04 | 20.00 / 57.80 / 72.30 | 94.96 (low resolution) | 26.7 | - | 24.21 |
| ping | 64 | shuttle | 64,899 | 3.96 | 27.80 / 56.10 / 80.30 | 131.49 (low resolution) | 26.7 | - | 30.82 |
| ping | 64 | shuttle-spin | 268,647 | 16.40 | 7.00 / 9.10 / 18.10 | 0.00 (low resolution) | 26.6 | - | 7.44 |
| ping | 64 | socket | 71,493 | 4.36 | 24.90 / 55.30 / 74.30 | 61.07 (low resolution) | 26.9 | - | 27.97 |
| slow | 1024 | pipe | 638 | 0.62 | - | 0.00 | 26.8 | 0 | 401.10 |
| slow | 1024 | shuttle | 644 | 0.63 | - | 3.94 | 26.8 | 240 | 397.44 |
| slow | 1024 | shuttle-spin | 644 | 0.63 | - | 3.91 | 26.7 | 240 | 397.32 |
| slow | 1024 | socket | 648 | 0.63 | - | 7.90 | 27.0 | 240 | 395.33 |
| stream | 0 | pipe | 283,422 | - | - | 189.29 (low resolution) | 26.6 | 32 | 57.81 |
| stream | 0 | shuttle | 157,626 | - | - | 128.55 (low resolution) | 26.6 | 223 | 103.94 |
| stream | 0 | shuttle-spin | 436,605 | - | - | 177.82 (low resolution) | 26.6 | 72 | 37.53 |
| stream | 0 | socket | 174,648 | - | - | 143.18 (low resolution) | 26.9 | 1 | 93.81 |
| stream | 64 | pipe | 285,508 | 17.43 | - | 197.42 (low resolution) | 28.4 | 49 | 57.39 |
| stream | 64 | shuttle | 155,568 | 9.50 | - | 150.53 (low resolution) | 28.4 | 213 | 105.32 |
| stream | 64 | shuttle-spin | 363,275 | 22.17 | - | 207.40 (low resolution) | 28.4 | 76 | 45.10 |
| stream | 64 | socket | 174,676 | 10.66 | - | 166.58 (low resolution) | 28.6 | 1 | 93.80 |
| stream | 1024 | pipe | 112,164 | 109.53 | - | 175.03 (low resolution) | 35.1 | 0 | 73.04 |
| stream | 1024 | shuttle | 135,107 | 131.94 | - | 128.85 (low resolution) | 35.1 | 209 | 60.63 |
| stream | 1024 | shuttle-spin | 307,148 | 299.95 | - | 138.19 (low resolution) | 35.1 | 275 | 26.67 |
| stream | 1024 | socket | 173,610 | 169.54 | - | 147.84 (low resolution) | 35.4 | 1 | 47.19 |
| stream | 65536 | pipe | 23,937 | 1,496.07 | - | 77.81 (low resolution) | 58.7 | 0 | 21.39 |
| stream | 65536 | shuttle | 58,577 | 3,661.08 | - | 168.10 (low resolution) | 62.5 | 74 | 8.74 |
| stream | 65536 | shuttle-spin | 83,157 | 5,197.34 | - | 0.00 (low resolution) | 62.6 | 24 | 6.16 |
| stream | 65536 | socket | 43,995 | 2,749.71 | - | 133.22 (low resolution) | 58.8 | 0 | 11.64 |
| stream | 1048576 | pipe | 1,864 | 1,864.37 | - | 176.65 (low resolution) | 60.9 | 0 | 17.16 |
| stream | 1048576 | shuttle | 2,058 | 2,057.89 | - | 101.31 (low resolution) | 68.9 | 23 | 15.55 |
| stream | 1048576 | shuttle-spin | 2,143 | 2,143.34 | - | 143.45 (low resolution) | 69.1 | 23 | 14.93 |
| stream | 1048576 | socket | 2,022 | 2,021.84 | - | 163.28 (low resolution) | 61.2 | 0 | 15.83 |

## local-windows / park (5 trials per case)

Spin budget 0 us, poll interval 0 us (zero selects notifications).

| Case | Bytes | Transport | msg/s | MiB/s | RTT p50 / p95 / p99 (us) | CPU % | Peak MiB | Stalls | Time ms |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| control | 64 | pipe | 70,003 | 4.27 | 22.60 / 62.50 / 87.20 | 109.38 (low resolution) | 26.5 | - | 14.29 |
| control | 64 | shuttle | 66,350 | 4.05 | 23.70 / 61.30 / 87.40 | 103.67 (low resolution) | 26.6 | - | 15.07 |
| control | 64 | shuttle-spin | 245,495 | 14.98 | 6.80 / 10.30 / 16.00 | 0.00 (low resolution) | 26.5 | - | 4.07 |
| control | 64 | socket | 82,394 | 5.03 | 18.40 / 47.30 / 69.70 | 128.74 (low resolution) | 26.8 | - | 12.14 |
| duplex | 1024 | pipe | 73,142 | 71.43 | - | 233.58 (low resolution) | 30.8 | 0 | 112.00 |
| duplex | 1024 | shuttle | 166,823 | 162.91 | - | 220.74 (low resolution) | 30.9 | 204 | 49.11 |
| duplex | 1024 | shuttle-spin | 179,730 | 175.52 | - | 209.94 (low resolution) | 30.9 | 22 | 45.58 |
| duplex | 1024 | socket | 201,099 | 196.39 | - | 239.88 (low resolution) | 31.1 | 0 | 40.74 |
| idle | 64 | pipe | - | - | - | 0.00 | 26.5 | - | 500.36 |
| idle | 64 | shuttle | - | - | - | 0.00 | 26.5 | - | 500.36 |
| idle | 64 | shuttle-spin | - | - | - | 99.89 | 26.4 | - | 500.54 |
| idle | 64 | socket | - | - | - | 0.00 | 26.7 | - | 500.37 |
| ping | 64 | pipe | 74,858 | 4.57 | 19.50 / 57.00 / 81.40 | 116.96 (low resolution) | 26.7 | - | 26.72 |
| ping | 64 | shuttle | 78,995 | 4.82 | 20.30 / 51.90 / 81.10 | 63.27 (low resolution) | 26.7 | - | 25.32 |
| ping | 64 | shuttle-spin | 212,888 | 12.99 | 8.90 / 12.20 / 15.40 | 332.55 (low resolution) | 26.6 | - | 9.39 |
| ping | 64 | socket | 70,745 | 4.32 | 19.90 / 56.50 / 85.10 | 116.73 (low resolution) | 27.0 | - | 28.27 |
| slow | 1024 | pipe | 636 | 0.62 | - | 3.88 | 26.7 | 0 | 402.33 |
| slow | 1024 | shuttle | 640 | 0.63 | - | 3.90 | 26.7 | 240 | 399.89 |
| slow | 1024 | shuttle-spin | 640 | 0.63 | - | 11.67 | 26.7 | 240 | 399.83 |
| slow | 1024 | socket | 644 | 0.63 | - | 3.92 | 27.0 | 240 | 397.46 |
| stream | 0 | pipe | 241,379 | - | - | 187.12 (low resolution) | 26.6 | 48 | 67.88 |
| stream | 0 | shuttle | 165,365 | - | - | 149.63 (low resolution) | 26.6 | 404 | 99.08 |
| stream | 0 | shuttle-spin | 329,452 | - | - | 175.30 (low resolution) | 26.6 | 330 | 49.73 |
| stream | 0 | socket | 151,250 | - | - | 159.61 (low resolution) | 26.8 | 0 | 108.32 |
| stream | 64 | pipe | 247,908 | 15.13 | - | 189.14 (low resolution) | 28.4 | 13 | 66.09 |
| stream | 64 | shuttle | 138,193 | 8.43 | - | 104.66 (low resolution) | 28.4 | 545 | 118.56 |
| stream | 64 | shuttle-spin | 304,582 | 18.59 | - | 174.72 (low resolution) | 28.4 | 332 | 53.79 |
| stream | 64 | socket | 144,382 | 8.81 | - | 144.96 (low resolution) | 28.6 | 0 | 113.48 |
| stream | 1024 | pipe | 90,447 | 88.33 | - | 163.16 (low resolution) | 35.0 | 0 | 90.57 |
| stream | 1024 | shuttle | 129,036 | 126.01 | - | 165.93 (low resolution) | 35.2 | 358 | 63.49 |
| stream | 1024 | shuttle-spin | 266,087 | 259.85 | - | 203.01 (low resolution) | 35.2 | 171 | 30.79 |
| stream | 1024 | socket | 141,058 | 137.75 | - | 135.26 (low resolution) | 35.3 | 0 | 58.08 |
| stream | 65536 | pipe | 19,006 | 1,187.88 | - | 113.81 (low resolution) | 58.6 | 0 | 26.94 |
| stream | 65536 | shuttle | 49,034 | 3,064.61 | - | 0.00 (low resolution) | 62.5 | 104 | 10.44 |
| stream | 65536 | shuttle-spin | 61,175 | 3,823.45 | - | 0.00 (low resolution) | 62.6 | 104 | 8.37 |
| stream | 65536 | socket | 40,429 | 2,526.83 | - | 246.76 (low resolution) | 58.9 | 0 | 12.66 |
| stream | 1048576 | pipe | 1,838 | 1,837.59 | - | 170.79 (low resolution) | 60.9 | 0 | 17.41 |
| stream | 1048576 | shuttle | 1,854 | 1,854.15 | - | 160.22 (low resolution) | 68.9 | 22 | 17.26 |
| stream | 1048576 | shuttle-spin | 1,765 | 1,765.26 | - | 164.19 (low resolution) | 69.0 | 23 | 18.13 |
| stream | 1048576 | socket | 2,050 | 2,049.84 | - | 100.09 (low resolution) | 61.1 | 0 | 15.61 |
