# Benchmarks de Compresión y Pruebas Estadísticas (Dieharder)

Este documento reúne los resultados reales medidos sobre **Archivero 2-Ádico v2.0.0** tanto en eficiencia de compresión frente a algoritmos estándar (`zlib`, `bz2`, `lzma`) como en calidad estadística y difusión criptográfica del cifrador **ABC**.

---

## 1. Entorno y reproducibilidad

- **Motor evaluado**: `build/archivero.exe` v2.0.0 (compilado con MSYS2 UCRT64 `g++ 16.1.0`, `-std=c++17 -O2`, OpenSSL `libcrypto.a` estático).
- **Comparadores**: biblioteca estándar de Python 3.14 (`zlib` nivel 6, `bz2` nivel 9, `lzma` preset 6).
- **Batería estadística**: `dieharder 3.31.1` ejecutado en WSL sobre el generador `tests/test_prng.cpp` compilado con `g++ -O3 -std=c++17 -lcrypto`.

### Cómo reproducir

```powershell
# Benchmarks de compresión + entropía, chi-cuadrado y avalancha
.venv\Scripts\python.exe scripts\run_benchmarks.py
```

```bash
# Batería Dieharder en WSL / Linux
g++ -O3 -std=c++17 -Isrc src/abc_cipher.cpp tests/test_prng.cpp -o /tmp/test_prng_wsl -lcrypto
for id in 0 2 3 4 8 9 10 11 12 13 15 16 17 100 101 102; do
    /tmp/test_prng_wsl | dieharder -g 200 -d "$id"
done
```

---

## 2. Comparativa de compresión

Todos los archivos se comprimieron, descomprimieron y verificaron byte a byte contra la entrada original. Los tiempos de **Archivero 2-Ádico** incluyen la invocación completa del subproceso CLI (`--compress` / `--encrypt` / `--decompress`).

| Conjunto de datos | Original | **2-Ádico plano** | **2-Ádico cifrado** | `zlib` (lvl 6) | `bz2` (lvl 9) | `lzma` (p6) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| **Código + LaTeX (proyecto real)** | 98,890 B | 35,902 B (**+63.7%**) | 35,906 B (**+63.7%**) | 25,457 B (+74.3%) | 24,076 B (+75.7%) | 23,360 B (+76.4%) |
| **Logs JSON estructurados (~256 KB)** | 262,144 B | 12,733 B (**+95.1%**) | 12,737 B (**+95.1%**) | 7,223 B (+97.2%) | 3,347 B (+98.7%) | 1,848 B (+99.3%) |
| **Binario heterogéneo (256 KB)** | 262,144 B | 136,958 B (**+47.8%**) | 136,962 B (**+47.8%**) | 133,712 B (+49.0%) | 133,007 B (+49.3%) | 133,916 B (+48.9%) |
| **PDF real (`documentation.pdf`)** | 556,037 B | 516,809 B (**+7.1%**) | 516,813 B (**+7.1%**) | 500,817 B (+9.9%) | 505,891 B (+9.0%) | 498,072 B (+10.4%) |
| **Alta entropía / ruido (128 KB)** | 131,072 B | 133,254 B (-1.7%) | 133,258 B (-1.7%) | 131,120 B (-0.0%) | 132,061 B (-0.8%) | 131,140 B (-0.1%) |

### Velocidad medida de Archivero 2-Ádico (MB/s)

| Conjunto de datos | Compresión plana | Descompresión plana | Compresión cifrada | Descompresión cifrada |
| --- | ---: | ---: | ---: | ---: |
| Código + LaTeX (proyecto real) | 3.42 MB/s | 3.77 MB/s | 4.17 MB/s | 2.73 MB/s |
| Logs JSON estructurados | 17.75 MB/s | 15.35 MB/s | 11.64 MB/s | 9.24 MB/s |
| Binario heterogéneo | 13.89 MB/s | 1.85 MB/s | 10.17 MB/s | 1.70 MB/s |
| PDF real (`documentation.pdf`) | 16.95 MB/s | 1.12 MB/s | 11.58 MB/s | 1.06 MB/s |
| Alta entropía / ruido | 7.25 MB/s | 0.96 MB/s | 5.05 MB/s | 0.87 MB/s |

### Análisis de resultados

- **Sobrecarga de cifrado casi nula**: el modo cifrado de doble capa añade exactamente **4 bytes** (el tag `OK2A`) respecto al modo plano.
- **Compresión competitiva en texto y binario mixto**: alcanza **95.1%** en logs JSON y **47.8%** en binario heterogéneo (a solo 1.2 pp de `zlib` y 1.1 pp de `lzma`).
- **Por qué `zlib`/`bz2`/`lzma` logran ratios mayores en algunos casos**:
  - Cada bloque `.lz2` guarda una tabla fija de **512 bytes** de longitudes (`compact_lengths`), mientras que `zlib` comprime dinámicamente el árbol y usa códigos extra para distancias/longitudes LZ77 (en lugar de 16 bits fijos para cada distancia).
  - En entradas de alta entropía o ya comprimidas (ruido / PDFs con streams Flate), esas cabeceras explican la pequeña expansión del 1.7%.
  - La descompresión es más lenta en datos de alta entropía porque `decode_symbol` busca linealmente entre los símbolos activos en cada bit consumido (optimizable en el futuro mediante una tabla de consulta por prefijo).

---

## 3. Métricas criptográficas (entropía, $\chi^2$ y avalancha)

Mediciones realizadas sobre el cuerpo de los archivos `.lz2` v2 (excluyendo los 8 bytes de cabecera `LZ2A`):

| Prueba | Muestra | Resultado | Referencia ideal |
| --- | --- | --- | --- |
| Entropía original | Código + LaTeX (98,890 B) | **4.9072 bits/byte** | — |
| Entropía solo comprimido | Código + LaTeX (`.lz2` plano) | **7.4771 bits/byte** | — |
| Entropía comprimido + cifrado | Código + LaTeX (`.lz2` cifrado) | **7.9946 bits/byte** | `8.0000` |
| Prueba $\chi^2$ de bytes | Código + LaTeX (`.lz2` cifrado) | **271.12** (`df=255`, `z=+0.71`) | ~`255` (`\|z\| < 2`) |
| Avalancha (1 char distinto en clave) | `ClavePrueba2026` vs `ClavePrueba2027` | **50.01%** (143,630 / 287,184 bits) | `~50.00%` |
| Entropía original / cifrada | Logs JSON (262,144 B) | `4.9166` → **7.9874 bits/byte** | `8.0000` |
| Prueba $\chi^2$ de bytes | Logs JSON (`.lz2` cifrado) | **223.71** (`df=255`, `z=-1.39`) | ~`255` (`\|z\| < 2`) |
| Difusión 1-bit en texto plano | Logs JSON (mismo `key`, 1 bit flips) | **33.30%** | Nota: propio de compresión previa a *stream cipher* |

---

## 4. Batería estadística Dieharder (sobre `ABC_Cipher`)

Se ejecutaron **16 pruebas de fiabilidad `Good`** (48 subpruebas en total) sobre el flujo binario de 32 bits generado por `tests/test_prng.cpp` (`"PruebaDieharder2026"`, sal `"DieharderSalt"`, bloque `0`):

**Resumen global**: **46 `PASSED`** · **2 `WEAK`** · **0 `FAILED`**

| ID | Prueba | Subpruebas | `p-value` | Resultado |
| ---: | --- | ---: | ---: | --- |
| `0` | `diehard_birthdays` | 1 | `0.66376964` | **PASSED** |
| `2` | `diehard_rank_32x32` | 1 | `0.23182817` | **PASSED** |
| `3` | `diehard_rank_6x8` | 1 | `0.31824060` | **PASSED** |
| `4` | `diehard_bitstream` | 1 | `0.20211051` | **PASSED** |
| `8` | `diehard_count_1s_str` | 1 | `0.83228994` | **PASSED** |
| `9` | `diehard_count_1s_byt` | 1 | `0.77316159` | **PASSED** |
| `10` | `diehard_parking_lot` | 1 | `0.76062712` | **PASSED** |
| `11` | `diehard_2dsphere` | 1 | `0.18909904` | **PASSED** |
| `12` | `diehard_3dsphere` | 1 | `0.85697957` | **PASSED** |
| `13` | `diehard_squeeze` | 1 | `0.22415201` | **PASSED** |
| `15` | `diehard_runs` (up / down) | 2 | `0.07719538` / `0.07998349` | **PASSED** (2/2) |
| `16` | `diehard_craps` (wins / throws) | 2 | `0.41793691` / `0.39982133` | **PASSED** (2/2) |
| `17` | `marsaglia_tsang_gcd` | 2 | `0.75855512` / `0.93066757` | **PASSED** (2/2) |
| `100` | `sts_monobit` | 1 | `0.47011831` | **PASSED** |
| `101` | `sts_runs` | 1 | `0.48833711` | **PASSED** |
| `102` | `sts_serial` (`ntup` 1–16) | 30 | rango `0.0166` – `0.9962` | **PASSED** (28/30), **WEAK** (2/30)* |

\*Las dos evaluaciones `WEAK` en `sts_serial` ocurren en `ntup=11` (`p=0.99587486`) y `ntup=13` (`p=0.99623874`). En Dieharder, un resultado `WEAK` marca valores extremos en el 1% de las colas (`p < 0.005` o `p > 0.995`), algo estadísticamente esperado ocasionalmente al evaluar 48 subpruebas simultáneas.

> **Nota de seguridad**: pasar pruebas estadísticas como Dieharder demuestra buena uniformidad aparente del keystream, pero **no sustituye** un criptoanálisis formal ni una auditoría de seguridad. Para datos sensibles en producción utiliza cifrados estándar auditados como AES-256-GCM o ChaCha20-Poly1305.
