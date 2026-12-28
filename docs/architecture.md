# Arquitectura Técnica y Formato `.lz2` v2

Este documento describe la estructura binaria, el flujo de compresión/cifrado y la interfaz CLI de **Archivero 2-Ádico v2.0.0**.

## 1. Formato del contenedor `.lz2` v2

Todo archivo generado por v2.0.0 inicia con una cabecera fija de **8 bytes**:

```text
Offset:  0    1    2    3    4       5       6     7
Valor:  'L'  'Z'  '2'  'A'  0x02   FLAGS   0x00  0x00
```

- **Magic (`0..3`)**: `4C 5A 32 41` (`"LZ2A"`).
- **Version (`4`)**: `0x02`.
- **Flags (`5`)**:
  - `0x00` (`FLAG_PLAIN`): flujo comprimido puro (sin contraseña ni `ABC_Cipher`).
  - `0x01` (`FLAG_ENCRYPTED`): flujo comprimido con Capa Interna ABC y envuelto por la Capa Externa ABC.
- **Reserved (`6..7`)**: `0x00 0x00`, reservado para futuras extensiones.

### Diferencia entre modos

| Característica | Solo Comprimir (`0x00`) | Comprimir y Cifrar (`0x01`) | Legacy v1 (sin cabecera) |
| --- | --- | --- | --- |
| Cabecera `LZ2A` | Sí (8 bytes) | Sí (8 bytes) | No |
| Tag de verificación `OK2A` | No | Sí (4 bytes dentro de la capa externa) | No |
| Capa Interna por bloque | Desactivada | Activa (`"CapaInterna_2Adica"`, `block_id`) | Activa |
| Escudo Externo global | Desactivado | Activo (`"CapaExterna_Final"`, `0`) | Activo |
| Requiere contraseña | No | Sí | Sí |

## 2. Estructura interna de cada bloque (32 KB)

El flujo comprimido se divide en bloques independientes de hasta `WINDOW_SIZE = 32768` bytes, manteniendo un diccionario LZ77 global continuo entre bloques:

1. **Bit de control (`is_last_block`)**: 1 bit alineado a frontera de byte (`0` = continúan bloques, `1` = último bloque).
2. **Mapa de longitudes (`compact_lengths`)**: 512 bytes con la longitud en bits ($0 \le l \le 64$) de cada símbolo del alfabeto (`0..255` literales, `256` = `END_OF_BLOCK`, `257..511` = longitudes de coincidencia LZ77).
3. **Flujo de tokens (LSB-first)**:
   - Literal: centro 2-ádico reflejado (`reverse_bits(center, l)`).
   - Coincidencia LZ77: centro de longitud + distancia de 16 bits.
   - En modo cifrado, cada bit del centro y los 16 bits de la distancia se mezclan mediante XOR con el keystream del cifrador ABC del bloque.
4. **Delimitador `END_OF_BLOCK` (`256`)**: cierra el bloque y da paso a la alineación de byte del siguiente.

## 3. Cifrador ABC y derivación de claves

La función `init_abc_from_password(ctx, password, salt, block_id)` realiza:

1. Concatenación `password || salt || std::to_string(block_id)`.
2. Hash SHA-256 mediante `EVP_Digest(..., EVP_sha256(), nullptr)` de OpenSSL.
3. Extracción de los primeros 64 bits como semilla para expandir el estado inicial `(c, x)` y las constantes topológicas `(a0, b0, a1, b1, a2)`.
4. Evolución no lineal con filtro de salida `S(x) ^ c_l` en bloques de 32 bits.

Las dos capas utilizan sales de contexto distintas para evitar reutilización de keystream:
- Capa interna (por bloque): `"CapaInterna_2Adica"` con `block_id = 0, 1, 2, ...`
- Capa externa (global): `"CapaExterna_Final"` con `block_id = 0`

## 4. Detección temprana de clave incorrecta

En el modo `FLAG_ENCRYPTED` de v2, antes del flujo comprimido (y dentro de la Capa Externa) se escriben los 4 bytes de verificación `"OK2A"`. Al descifrar, si estos 4 bytes no coinciden tras retirar el escudo externo, el motor aborta de inmediato con código de salida `2` sin intentar parsear datos corruptos.

## 5. Especificación CLI

| Comando | Descripción |
| --- | --- |
| `--compress <in> <out>` | Genera `.lz2` v2 en modo `FLAG_PLAIN`. |
| `--encrypt <in> <out> <password>` | Genera `.lz2` v2 en modo `FLAG_ENCRYPTED`. |
| `--decompress <in> <out> [password]` | Extrae auto-detectando v2 plano, v2 cifrado o legacy v1. |
| `--inspect <in>` | Imprime `LZ2_PLAIN`, `LZ2_ENCRYPTED`, `LEGACY_ENCRYPTED` o `INVALID`. |
| `--version` | Muestra `Archivero 2-Adico v2.0.0`. |
| `--help` | Muestra la ayuda en español. |

### Códigos de salida

- `0`: operación completada con éxito.
- `1`: error de sintaxis, archivo inaccesible o flujo corrupto.
- `2`: contraseña requerida, vacía o incorrecta.
