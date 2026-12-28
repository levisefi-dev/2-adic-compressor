# 🛡️ Archivero 2-Ádico

[![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white)](https://isocpp.org/)
[![Python](https://img.shields.io/badge/Python-3.10%2B-3776AB?logo=python&logoColor=white)](https://www.python.org/)
[![PyQt6](https://img.shields.io/badge/GUI-PyQt6-41CD52?logo=qt&logoColor=white)](https://www.riverbankcomputing.com/software/pyqt/)
[![OpenSSL](https://img.shields.io/badge/Crypto-OpenSSL%20EVP-721412?logo=openssl&logoColor=white)](https://www.openssl.org/)
[![Platform](https://img.shields.io/badge/Plataforma-Windows%20x64-0078D6?logo=windows&logoColor=white)](https://github.com/levisefi-dev/2-adic-compressor/releases/latest)
[![Release](https://img.shields.io/badge/Release-v2.0.0-brightgreen?logo=github)](https://github.com/levisefi-dev/2-adic-compressor/releases/latest)
[![License: MIT](https://img.shields.io/badge/Licencia-MIT-yellow.svg)](LICENSE)

**Archivero 2-Ádico** es un compresor y cifrador experimental de archivos que combina **filtrado LZ77**, **codificación de Huffman canónica reinterpretada en el anillo de enteros 2-ádicos $\mathbb{Z}_2$** y un **cifrador de flujo ABC de doble capa** que opera directamente sobre los bits de salida.

---

## ✨ Características principales

- **Modos claramente separados**
  - **📦 Solo Comprimir**: compresión 2-ádica pura (`LZ77 + Huffman` en $\mathbb{Z}_2$) sin contraseña ni sobrecarga criptográfica.
  - **🛡️ Comprimir y Cifrar**: compresión integrada con cifrado **ABC de doble capa** (capa interna por bloque sobre centros Huffman y distancias LZ77 + escudo externo global).
- **Contenedor `.lz2` v2 auto-detectable**: cabecera binaria de 8 bytes (`LZ2A` + versión + flags) que permite a la GUI y la CLI saber automáticamente si un archivo está solo comprimido, cifrado o en formato legacy v1.
- **Drag & Drop mejorado en PyQt6**:
  - Soporta **múltiples archivos y carpetas completas** (empaquetado recursivo con `tar`).
  - Prevención automática de duplicados, íconos por tipo, tamaño individual y barra de resumen total.
  - Auto-detección instantánea al arrastrar un archivo `.lz2` o `.lv2` (muestra el campo de contraseña solo cuando hace falta).
  - Ejecución asíncrona en segundo plano (`QThread`) con barra de progreso y reporte de ahorro de tamaño.
- **Motor C++17 independiente y rápido**: compilado de forma estática sin DLLs externas en Windows, utilizable tanto desde la GUI como por línea de comandos (CLI).
- **Compatibilidad hacia atrás**: extrae archivos cifrados creados con la versión v1.5 (`.lv2` / `.lz2` sin cabecera v2).

---

## ⬇️ Descarga e Instalación

> **[Descargar la última versión (Windows x64) → Releases](https://github.com/levisefi-dev/2-adic-compressor/releases/latest)**

Tienes tres formas de instalar o usar **Archivero 2-Ádico**:

1. **Instalador de Windows (recomendado)**
   1. Ve a la página de [Releases](https://github.com/levisefi-dev/2-adic-compressor/releases/latest) y descarga **`Archivero2Adico-v2.0.0-Setup.exe`**.
   2. Ejecútalo y sigue el asistente (no requiere permisos de administrador si instalas solo para tu usuario).
   3. El instalador crea accesos directos y asocia automáticamente las extensiones **`.lz2`** y **`.lv2`**.

2. **Versión portable (sin instalación)**
   1. Descarga **`Archivero2Adico-v2.0.0-Windows-Portable.zip`** desde [Releases](https://github.com/levisefi-dev/2-adic-compressor/releases/latest).
   2. Descomprime la carpeta en cualquier ubicación.
   3. Abre **`Archivero2Adico.exe`** (el motor `archivero.exe` ya está incluido dentro, sin DLLs externas).

3. **Desde el código fuente**
   Consulta la sección [Compilación desde código fuente](#%EF%B8%8F-compilación-desde-código-fuente) más abajo.

---

## 📊 Benchmarks y Pruebas Estadísticas

Resumen de mediciones reales de la v2.0.0 (detalle completo y cómo reproducirlo en [docs/benchmarks.md](docs/benchmarks.md)):

### Comparativa de compresión

| Archivo de prueba | Original | **2-Ádico plano** | **2-Ádico cifrado** | `zlib` (lvl 6) | `bz2` (lvl 9) | `lzma` (p6) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Código + LaTeX (proyecto real) | 98,890 B | **+63.7%** (35.1 KB) | **+63.7%** | +74.3% | +75.7% | +76.4% |
| Logs JSON estructurados | 262,144 B | **+95.1%** (12.4 KB) | **+95.1%** | +97.2% | +98.7% | +99.3% |
| Binario heterogéneo (256 KB) | 262,144 B | **+47.8%** (133.7 KB) | **+47.8%** | +49.0% | +49.3% | +48.9% |
| PDF real (`documentation.pdf`) | 556,037 B | **+7.1%** (504.7 KB) | **+7.1%** | +9.9% | +9.0% | +10.4% |
| Alta entropía / ruido (128 KB) | 131,072 B | -1.7% | -1.7% | -0.0% | -0.8% | -0.1% |

### Cifrador ABC: métricas criptográficas y Dieharder

| Prueba | Resultado |
| --- | --- |
| Entropía de Shannon (`.lz2` cifrado, código + LaTeX) | **7.9946 bits/byte** (ideal `8.0000`) |
| Uniformidad $\chi^2$ (`df = 255`) | **271.12** (`z = +0.71`) |
| Avalancha (1 carácter distinto en clave) | **50.01%** de bits distintos (ideal `~50%`) |
| Batería **Dieharder 3.31.1** (16 pruebas `Good` / 48 subpruebas) | **46 `PASSED`**, **2 `WEAK`** (`sts_serial`), **0 `FAILED`** |

---

## 🏗️ Arquitectura

```mermaid
flowchart LR
    A[Archivos / Carpetas] --> B[Empaquetado TAR]
    B --> C{Modo seleccionado}
    C -->|Solo Comprimir| D[LZ77 + Huffman 2-adico]
    D --> E["Cabecera LZ2A v2 (FLAG_PLAIN)"]
    E --> F[Archivo .lz2 plano]

    C -->|Comprimir y Cifrar| G["Tag OK2A + LZ77 + Huffman 2-adico<br/>+ Capa Interna ABC por bloque"]
    G --> H["Cabecera LZ2A v2 (FLAG_ENCRYPTED)<br/>+ Escudo Externo ABC"]
    H --> I[Archivo .lz2 cifrado]
```

### Estructura de cabecera `.lz2` v2 (8 bytes)

| Offset | Tamaño | Campo | Descripción |
| --- | --- | --- | --- |
| `0x00` | 4 bytes | `Magic` | `LZ2A` (`0x4C 0x5A 0x32 0x41`) |
| `0x04` | 1 byte | `Version` | `0x02` |
| `0x05` | 1 byte | `Flags` | `0x00` = Solo comprimido · `0x01` = Comprimido y cifrado |
| `0x06` | 2 bytes | `Reserved` | `0x00 0x00` |

Consulta la especificación completa en [docs/architecture.md](docs/architecture.md).

---

## 🧮 Fundamentos Matemáticos

El motor traduce el árbol de Huffman de cada bloque de 32 KB a una partición del espacio ultramétrico $\mathbb{Z}_2$:

- La longitud $l$ de cada código libre de prefijos determina el radio $2^{-l}$ de una bola abierta-cerrada (*clopen*) $B(c, 2^{-l})$.
- Los centros canónicos se generan deterministamente a partir del arreglo de longitudes y se reflejan bit a bit (`reverse_bits`) para alinear la raíz del árbol con el bit menos significativo (LSB) que procesan `BitWriter` y `BitReader`.
- En el modo cifrado, el generador dinámico **ABC** (derivado con SHA-256 mediante OpenSSL EVP y constantes topológicas de Kotomina) enmascara bit a bit cada centro y cada distancia LZ77 dentro de la **Capa Interna**, y envuelve el flujo final con un **Escudo Externo** independiente.

Documentación teórica y formal incluida en el repositorio:
- [docs/teoria_2adica.md](docs/teoria_2adica.md) — Explicación teórica completa en Markdown (topología $\mathbb{Z}_2$, Shannon vs. 2-ádico, LZ77 + Huffman canónico, T-funciones, cifrador ABC y análisis crítico de seguridad)
- [docs/documentation.pdf](docs/documentation.pdf) ([fuente LaTeX](docs/documentation.tex)) — *Compresor Topológico 2-Ádico: Arquitectura Algorítmica, Embebimiento Geométrico y Cifrado ABC*
- [docs/architecture.md](docs/architecture.md) — Especificación binaria del contenedor `.lz2` v2 y contrato CLI
- [docs/benchmarks.md](docs/benchmarks.md) — Comparativas de compresión, entropía, avalancha y resultados de Dieharder

---

## 🚀 Uso

### Interfaz Gráfica (GUI)
1. Elige el modo en la parte superior: **📦 Solo Comprimir** o **🛡️ Comprimir y Cifrar**.
2. Arrastra archivos o carpetas completas (o usa **+ Archivos** / **+ Carpeta**).
3. Si elegiste cifrado, ingresa tu contraseña maestra (puedes mostrarla/ocultarla con `👁`).
4. Pulsa el botón principal y elige dónde guardar el archivo `.lz2`.
5. Para extraer, arrastra un archivo `.lz2` o `.lv2` y pulsa **📂 Extraer Archivo** (si está cifrado, la app te pedirá la contraseña automáticamente).

### Línea de Comandos (CLI)

```powershell
# Solo comprimir (sin contraseña)
.\archivero.exe --compress entrada.tar salida.lz2

# Comprimir y cifrar (doble capa ABC)
.\archivero.exe --encrypt entrada.tar salida.lz2 "MiClaveSegura"

# Extraer (auto-detecta plano, cifrado v2 o legacy v1)
.\archivero.exe --decompress salida.lz2 recuperado.tar
.\archivero.exe --decompress salida.lz2 recuperado.tar "MiClaveSegura"

# Inspeccionar tipo de contenedor
.\archivero.exe --inspect salida.lz2
```

Códigos de salida:
- `0` — Éxito
- `1` — Error de argumentos, E/S o archivo corrupto
- `2` — Contraseña requerida o incorrecta

---

## 🛠️ Compilación desde código fuente

### Requisitos
- **Compilador C++17** (MinGW-w64 / MSYS2 UCRT64 o Strawberry Perl GCC en Windows)
- **OpenSSL** (`libcrypto` / headers `openssl/evp.h`)
- **Python 3.10+** con `pip install -r requirements.txt`
- **Inno Setup 6/7** *(opcional, solo para generar el instalador `.exe`)*

### Compilación automatizada (Windows)

```powershell
powershell -ExecutionPolicy Bypass -File scripts/build_release.ps1
```

Este script:
1. Compila `build/archivero.exe` enlazando OpenSSL y runtime de C/C++ de forma estática.
2. Compila y ejecuta las pruebas de integración (`build/test_engine.exe`).
3. Empaqueta la GUI con PyInstaller en `dist/Archivero2Adico/`.
4. Genera el paquete portable ZIP y (si Inno Setup está instalado) el instalador `.exe` en `release/`.

### Compilación con CMake

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

---

## 📁 Estructura del repositorio

```text
├── src/                    # Motor C++17 (LZ77, Huffman 2-ádico, cifrador ABC y CLI)
├── gui/                    # Interfaz gráfica PyQt6 y archivo .spec de PyInstaller
├── tests/                  # Pruebas unitarias/integración del motor y generador PRNG
├── docs/                   # Especificación de arquitectura y documentos LaTeX/PDF
├── installer/              # Script de Inno Setup para el instalador Windows
├── scripts/                # Scripts de compilación y empaquetado de releases
├── .github/workflows/      # Integración continua y publicación automática de releases
├── CMakeLists.txt
├── requirements.txt
├── CHANGELOG.md
└── LICENSE
```

---

## ⚠️ Aviso de seguridad

Este proyecto tiene fines **académicos, educativos y experimentales**. El cifrador ABC implementado es un prototipo de investigación basado en dinámica algebraica 2-ádica y **no ha sido sometido a auditorías criptográficas formales**. Para datos altamente sensibles en entornos de producción se recomienda utilizar estándares ampliamente auditados (como AES-256-GCM o ChaCha20-Poly1305).

---

## 👤 Autoría y licencia

Desarrollado por **Levia Sefira Mendieta Noguez**.  
Distribuido bajo la licencia [MIT](LICENSE).
