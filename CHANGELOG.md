# Changelog

Todos los cambios notables de **Archivero 2-Ádico** se documentan en este archivo.

## [2.0.0] - 2026-12-28

### Añadido
- Separación explícita entre **Solo Comprimir** (`--compress`) y **Comprimir y Cifrar** (`--encrypt`).
- Nuevo formato de contenedor `.lz2` v2 con cabecera de 8 bytes (`LZ2A` + versión `0x02` + flags) y etiqueta interna de verificación `OK2A` para detección rápida de clave incorrecta.
- Comando CLI `--inspect` para identificar el tipo de archivo (`LZ2_PLAIN`, `LZ2_ENCRYPTED`, `LEGACY_ENCRYPTED` o `INVALID`).
- Comandos CLI `--version` y `--help`, además de códigos de salida estandarizados (`0` éxito, `1` error general, `2` autenticación).
- Interfaz gráfica PyQt6 renovada:
  - Selector de modo segmentado que muestra/oculta el campo de contraseña automáticamente.
  - Botón para mostrar/ocultar contraseña (`👁`).
  - Soporte de **carpetas completas** en drag & drop y botón `+ Carpeta`.
  - Prevención de duplicados, íconos por tipo, tamaño por elemento y barra de resumen.
  - Banner de auto-detección al arrastrar un archivo `.lz2` o `.lv2`.
  - Ejecución asíncrona en `QThread` con barra de progreso y reporte de ahorro de tamaño.
- Suite de pruebas automáticas en C++ (`tests/test_engine.cpp`) cubriendo modo plano, cifrado multi-bloque, archivo vacío, símbolo único y CLI.
- `CMakeLists.txt`, script de release `scripts/build_release.ps1` y workflow de GitHub Actions (`.github/workflows/release.yml`).
- Documentación completa: `README.md`, `docs/architecture.md`, `LICENSE` (MIT) y `docs/RELEASE_NOTES_v2.0.0.md`.

### Cambiado
- Reorganización completa del repositorio en `src/`, `gui/`, `tests/`, `docs/`, `installer/`, `scripts/`.
- Migración de `SHA256()` deprecado a `EVP_Digest(..., EVP_sha256(), ...)` en `src/abc_cipher.cpp`.
- Archivos temporales de cifrado/descifrado ahora se crean con nombre único en el directorio temporal del sistema con limpieza RAII (en lugar de `temp_aislado.lz2`).
- Extracción `tar` segura usando `filter="data"`.
- `uac_admin=False` en PyInstaller para permitir arrastrar archivos desde el Explorador de Windows sin bloqueos UIPI.
- Enlace estático completo en Windows para evitar dependencias DLL externas de OpenSSL o MinGW.

### Corregido
- Bug en el caso de un solo símbolo en el árbol de Huffman (`heap.size == 1`), que indexaba por `node_idx` en vez de `symbol`.
- Validaciones de límites en el decodificador (longitudes `> 64` y distancias LZ77 fuera de ventana) y manejo seguro de archivos de 0 bytes.
- Cierre correcto de descriptores `FILE*` y liberación de memoria en rutas de error.
- Firma desactualizada de `init_abc_from_password` en `tests/test_prng.cpp`.
- Bloque `[Registry]` duplicado y rutas absolutas en el instalador de Inno Setup.

## [1.5.0]
- Primera versión funcional con arquitectura de doble capa ABC, interfaz PyQt6 básica e instalador Inno Setup.
