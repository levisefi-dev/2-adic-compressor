# Archivero 2-Ádico v2.0.0

Primera versión pública documentada y lista para descarga directa en Windows x64.

## 🚀 Novedades principales

- **Compresión y cifrado separados**: ahora puedes elegir entre **📦 Solo Comprimir** (sin contraseña) y **🛡️ Comprimir y Cifrar** (doble capa ABC por bits).
- **Contenedor `.lz2` v2 auto-detectable**: el programa identifica automáticamente si un archivo es solo comprimido, cifrado v2 o legacy v1 al arrastrarlo o abrirlo con `--decompress` / `--inspect`.
- **Drag & Drop mejorado**: arrastra archivos múltiples o **carpetas completas**, sin duplicados, con íconos por tipo, tamaño individual, resumen total y ejecución en segundo plano sin congelar la ventana.
- **Compatibilidad legacy**: sigue abriendo archivos cifrados creados con la v1.5 (`.lv2` / `.lz2`).
- **Motor C++17 portátil**: compilado estáticamente sin requerir DLLs adicionales de OpenSSL ni MinGW.

## 📦 Descargas

- `Archivero2Adico-v2.0.0-Setup.exe` — Instalador para Windows x64 (asocia automáticamente `.lz2` y `.lv2`).
- `Archivero2Adico-v2.0.0-Windows-Portable.zip` — Versión portable lista para descomprimir y usar.

## 🛠️ Cambios técnicos destacados

- Migración de hash KDF a OpenSSL EVP (`EVP_sha256`).
- Validaciones de seguridad en decodificador y manejo limpio de archivos vacíos y de símbolo único.
- Corrección de `uac_admin=False` para habilitar drag & drop directo desde el Explorador de Windows.
- Suite de pruebas automáticas en C++ (`test_engine.exe`).

> **Nota**: Proyecto experimental con fines académicos y educativos. Consulta el `README.md` y la documentación en `docs/` para más detalles.
