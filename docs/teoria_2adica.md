# Fundamentos Teóricos: Compresión y Criptografía en $\mathbb{Z}_2$

Este documento presenta la fundamentación matemática y algorítmica de **Archivero 2-Ádico v2.0.0**, alineada estrictamente con la implementación real en `src/`. Reemplaza al borrador previo (`ensayo_modular_2adico.tex`), corrigiendo notación, definiciones de T-funciones y fragmentos de código.

Para la demostración geométrica y diagramas en TikZ, consulta la documentación formal en [documentation.pdf](documentation.pdf) ([fuente LaTeX](documentation.tex)). Para la especificación binaria exacta del contenedor `.lz2` v2, revisa [architecture.md](architecture.md).

---

## 1. El espacio métrico ultramétrico $\mathbb{Z}_2$

El anillo de los enteros 2-ádicos $\mathbb{Z}_2$ puede construirse como el límite inverso del sistema de anillos cociente:

$$\mathbb{Z}_2 = \varprojlim_{n \ge 1} \mathbb{Z}/2^n\mathbb{Z}$$

De forma concreta, cada elemento $x \in \mathbb{Z}_2$ se representa mediante una serie formal infinita de bits:

$$x = \sum_{i=0}^{\infty} b_i \, 2^i, \qquad b_i \in \{0, 1\}$$

### Valuación y métrica 2-ádica

Para todo $x \in \mathbb{Z}_2 \setminus \{0\}$, la **valuación 2-ádica** $v_2(x)$ es el mayor entero $k \ge 0$ tal que $2^k \mid x$ (es decir, el índice del primer bit igual a `1` comenzando desde el bit menos significativo, LSB). Por convención, $v_2(0) = +\infty$.

A partir de $v_2$ se define la norma y la distancia 2-ádica:

$$|x|_2 = 2^{-v_2(x)}, \qquad d_2(x, y) = |x - y|_2 = 2^{-v_2(x-y)}$$

Esta métrica es **ultramétrica** (no arquimediana), pues satisface la desigualdad triangular fuerte:

$$d_2(x, y) \le \max\{d_2(x, z), \, d_2(z, y)\} \qquad \forall x, y, z \in \mathbb{Z}_2$$

### Consecuencia topológica: bolas *clopen* y disyunción estricta

Para cualquier centro $c \in \mathbb{Z}_2$ y profundidad $l \in \mathbb{N}$, la bola de radio $r = 2^{-l}$ coincide con una clase de congruencia módulo $2^l$:

$$B_{2^{-l}}(c) = \{x \in \mathbb{Z}_2 : |x - c|_2 \le 2^{-l}\} = c + 2^l\mathbb{Z}_2$$

Debido a la desigualdad ultramétrica:
1. Cada bola es simultáneamente abierta y cerrada (*clopen*).
2. **Dadas dos bolas cualesquiera en $\mathbb{Z}_2$, o bien son mutuamente disjuntas, o bien una está contenida íntegramente en la otra.**

Esta propiedad es el puente exacto entre la topología de $\mathbb{Z}_2$ y los **códigos libres de prefijos**: dos palabras de código distintas nunca pueden ser prefijo una de la otra si y solo si las bolas 2-ádicas que inducen son disjuntas.

---

## 2. Teoría de la Información (Shannon) vs. Geometría 2-ádica

Ambos marcos parten de intuiciones distintas pero convergen en la misma condición estructural sobre el espacio de códigos:

| Propiedad | Enfoque de Shannon | Enfoque Geométrico 2-ádico |
| --- | --- | --- |
| **Estructura base** | Espacio de probabilidad $(S, P)$ | Anillo topológico ultramétrico $(\mathbb{Z}_2, d_2)$ |
| **Noción de cercanía** | Frecuencia / probabilidad de aparición | Cantidad de bits menos significativos compartidos |
| **Símbolo codificado** | Palabra binaria libre de prefijos de longitud $l_i$ | Bola *clopen* $B_{2^{-l_i}}(c_i) = c_i + 2^{l_i}\mathbb{Z}_2$ |
| **Condición de decodificación única** | Ninguna palabra es prefijo de otra | Las bolas son disjuntas dos a dos |
| **Identidad de Kraft** | $\sum_{i=1}^{n} 2^{-l_i} \le 1$ | $\sum_{i=1}^{n} \mu\big(c_i + 2^{l_i}\mathbb{Z}_2\big) \le 1$ (medida de Haar) |
| **Cota / objetivo** | Minimizar $L(C) = \sum p_i l_i \ge H(X)$ | Particionar $\mathbb{Z}_2$ en bolas de medida $2^{-l_i}$ sin solapamiento |

Con la medida normalizada de Haar $\mu$ sobre $\mathbb{Z}_2$ (tal que $\mu(\mathbb{Z}_2) = 1$), cada bola $c + 2^l\mathbb{Z}_2$ tiene medida exacta $\mu(c + 2^l\mathbb{Z}_2) = 2^{-l}$. Para un árbol de Huffman completo (sin nodos internos con un solo hijo), la partición cubre todo $\mathbb{Z}_2$ y satisface la igualdad:

$$\sum_{i=1}^{n} 2^{-l_i} = 1$$

---

## 3. Compresión por bloques: LZ77 + Huffman canónico en $\mathbb{Z}_2$

El motor (`src/compressor_2adic.cpp`) procesa el flujo en bloques de hasta `WINDOW_SIZE = 32768` bytes (32 KB), manteniendo un diccionario LZ77 continuo entre bloques para aprovechar coincidencias históricas previas.

### 3.1 Filtrado espacial LZ77

Para cada posición se busca la coincidencia más larga en la ventana circular mediante una tabla hash de 3 bytes (`HASH_BITS = 16`, 65 536 entradas) y una lista enlazada de posiciones previas (`prev[WINDOW_SIZE]`):

- `MIN_MATCH = 3`: longitud mínima para emitir una referencia.
- `MAX_LOOKAHEAD = 256`: longitud máxima por coincidencia.
- `MAX_CHAIN_LENGTH = 4096`: cota para evitar degradación cuadrática en patrones adversos.

El alfabeto intermedio tiene tamaño `ALPHABET_SIZE = 512`:
- `0..255`: literales (bytes puros).
- `256`: símbolo reservado `END_OF_BLOCK`.
- `257..511`: longitudes de coincidencia LZ77, codificadas como `MATCH_OFFSET + (length - MIN_MATCH)`.

### 3.2 Regularización de frecuencias y longitudes

Si un símbolo es extremadamente raro ($p_i \to 0$), un árbol de Huffman sin acotar podría producir longitudes $l_i > 64$ y desbordar los enteros de 64 bits (`uint64_t`). Para evitarlo, el motor aplica un suavizado aditivo tipo Laplace a toda frecuencia no nula:

$$f_i' = f_i + 50 \qquad (\text{constante } \texttt{FREQ\_SMOOTHING = 50})$$

A partir del árbol construido con un *Min-Heap*, las longitudes exactas $l_i$ se obtienen mediante un recorrido en profundidad (`calculate_lengths`). En el caso degenerado de un único símbolo activo (`heap.size == 1`), se asigna directamente $l = 1$.

### 3.3 Generación determinista de centros y reflexión (`reverse_bits`)

En lugar de serializar el árbol completo, cada bloque solo almacena el mapa `compact_lengths` (512 bytes). Tanto el compresor como el descompresor reconstruyen los mismos centros canónicos con `generate_2adic_centers`:

```cpp
// src/compressor_2adic.cpp
for (int l = 1; l <= max_len; l++) {
    for (int i = 0; i < num_symbols; i++) {
        if (symbol_lengths[i] == l) {
            if (is_first) {
                out_centers[i] = 0;
                last_len = l;
                is_first = 0;
            } else {
                int shift = l - last_len;
                c = (c + 1) << shift;
                out_centers[i] = c;
                last_len = l;
            }
        }
    }
}
```

Los centros resultantes tienen el prefijo más cercano a la raíz en los bits **más significativos** (MSB). Como `BitWriter` y `BitReader` empaquetan y leen bits en orden **LSB-first** (del bit $2^0$ hacia arriba), se aplica la involución `reverse_bits(center, length)`:

```cpp
// src/compressor_2adic.cpp
static uint64_t reverse_bits(uint64_t code, int length) {
    uint64_t rev = 0;
    for (int i = 0; i < length; i++) {
        rev = (rev << 1) | ((code >> i) & 1ULL);
    }
    return rev;
}
```

### 3.4 Decodificación por pertenencia modular (`decode_symbol`)

El decodificador no instancia punteros ni recorre nodos en memoria. A medida que consume bits $b_0, b_1, \dots, b_{l-1}$ desde el LSB (descifrándolos con XOR si el modo cifrado está activo), acumula el entero parcial:

$$x_l = \sum_{j=0}^{l-1} b_j \, 2^j$$

Como las bolas $B_{2^{-l_i}}(c_i^{\text{rev}})$ son disjuntas dos a dos, el primer instante en que existe un símbolo $i$ con $l_i = l$ y $x_l = c_i^{\text{rev}}$ identifica de manera única la hoja correspondiente.

---

## 4. Criptografía 2-ádica: T-funciones y el Cifrador ABC

Cuando se activa el modo cifrado (`src/abc_cipher.cpp`), el motor añade un cifrado de flujo basado en dinámica algebraica sobre $\mathbb{Z}_2$, inspirado en el marco de T-funciones y generadores ABC de Vladimir Anashin.

### 4.1 T-funciones y continuidad en $\mathbb{Z}_2$

Una función $f: \mathbb{Z}_2 \to \mathbb{Z}_2$ es una **T-función** si el $k$-ésimo bit de la salida depende únicamente de los primeros $k$ bits ($0, \dots, k-1$) de la entrada. Equivalentemente, es **1-Lipschitz** (no expansiva) respecto a la métrica 2-ádica:

$$x \equiv y \pmod{2^k} \implies f(x) \equiv f(y) \pmod{2^k} \qquad \forall k \ge 1$$

Por ejemplo, las sumas enteras módulo $2^n$, las multiplicaciones por constantes y las operaciones bit a bit (`XOR`, `AND`, `OR`) son T-funciones; en cambio, los desplazamientos a la derecha (`>>`) rompen la propiedad triangular inferior.

### 4.2 Derivación de clave y constantes de Kotomina (`init_abc_from_password`)

La semilla inicial de 64 bits se deriva con **SHA-256** a través de la API EVP de OpenSSL sobre la concatenación de contraseña, sal de contexto e identificador de bloque:

$$\text{seed} = \operatorname{Trunc}_{64}\!\big(\operatorname{SHA\text{-}256}(\text{password} \parallel \text{salt} \parallel \text{block\_id})\big)$$

Luego se expanden el estado inicial y las constantes topológicas mediante el generador lineal congruencial:

$$s_{k+1} = 6364136223846793005 \cdot s_k + 1 \pmod{2^{64}}$$

asignando:

```cpp
// src/abc_cipher.cpp
ctx->c  = EXPAND_KEY | 1ULL;                    // Impar (unidad en Z_2)
ctx->x  = (uint32_t)(EXPAND_KEY >> 32);

ctx->a0 = (uint32_t)(EXPAND_KEY >> 32) | 1U;    // Impar (a0 ≡ 1 mod 2)
ctx->b0 = (uint32_t)(EXPAND_KEY >> 32) & ~3U;   // Múltiplo de 4 (≡ 0 mod 4)
ctx->a1 = (uint32_t)(EXPAND_KEY >> 32) & ~3U;   // Múltiplo de 4
ctx->b1 = (uint32_t)(EXPAND_KEY >> 32) & ~3U;   // Múltiplo de 4
ctx->a2 = (uint32_t)(EXPAND_KEY >> 32) & ~3U;   // Múltiplo de 4
```

Las máscaras `| 1` y `& ~3` no son arbitrarias: garantizan que los parámetros pertenezcan a las clases residuales adecuadas para que la transición sea biyectiva y evite colapsos triviales en los bits de menor orden (el multiplicador `6364136223846793005` satisface $\equiv 1 \pmod{4}$ y la constante aditiva `1` es impar, condición clásica de periodo completo $2^{64}$ del LCG de 64 bits según el teorema de Hull–Dobell).

### 4.3 Órbita ABC y filtro de salida no lineal (`abc_next`)

En cada paso, el generador actualiza el estado lineal $c \in \mathbb{Z}/2^{64}\mathbb{Z}$ y el estado no lineal $x \in \mathbb{Z}/2^{32}\mathbb{Z}$:

1. **Actualización LCG de 64 bits**:
   $$c \leftarrow (6364136223846793005 \cdot c + 1) \bmod 2^{64}$$
   dividiendo $c$ en mitad alta $c_l = \lfloor c / 2^{32} \rfloor$ y mitad baja $c_r = c \bmod 2^{32}$.

2. **Mezcla aritmético-booleana** (alternando suma modular y `XOR`):
   $$h(x) = \Big(\big(((x + a_0) \oplus b_0) + a_1\big) \oplus b_1\Big) + a_2 \pmod{2^{32}}$$
   $$x \leftarrow (c_r + h(x)) \bmod 2^{32}$$

3. **Filtro de salida $S(x)$** (Proposición 9.2) y combinación final:
   $$S(x) = 1 + \sum_{j=0}^{31} \operatorname{bit}_{31-j}(x) \cdot (2j + 1) \, 2^j \pmod{2^{32}}$$
   $$\text{salida} = S(x) \oplus c_l$$

El objetivo del filtro $S(x)$ y el `XOR` con la mitad superior $c_l$ (que sí introduce difusión de bits altos hacia bits bajos) es romper la estructura de T-función pura en la salida observable.

---

## 5. Arquitectura v2.0.0: separación de modos y doble capa

En v2.0.0, **comprimir** y **cifrar** están explícitamente separados en el contenedor `.lz2` v2:

- **Modo `Solo Comprimir` (`FLAG_PLAIN = 0x00`)**: escribe la cabecera de 8 bytes `LZ2A\x02\x00\x00\x00` seguida del flujo `LZ77 + Huffman 2-ádico` puro, sin instanciar `ABC_Cipher` y sin requerir contraseña.
- **Modo `Comprimir y Cifrar` (`FLAG_ENCRYPTED = 0x01`)**: aplica dos capas independientes con sales de contexto distintas:
  1. **Capa Interna (por bloque)**: inicializa `ABC_Cipher` con sal `"CapaInterna_2Adica"` y el índice `block_id`. Aplica XOR bit a bit a cada centro Huffman, cada `END_OF_BLOCK` y los 16 bits de cada distancia LZ77. Precede al flujo con la etiqueta de verificación `"OK2A"` (4 bytes).
  2. **Capa Externa (global)**: inicializa otro `ABC_Cipher` con sal `"CapaExterna_Final"` y `block_id = 0`, y aplica XOR byte a byte sobre el conjunto `[OK2A || flujo interno]`. El resultado se precede de la cabecera en claro `LZ2A\x02\x01\x00\x00`.

Al descifrar, la etiqueta `"OK2A"` permite detectar una contraseña incorrecta antes de intentar reconstruir el primer árbol de Huffman, devolviendo código de salida `2`.

---

## 6. Análisis crítico de seguridad y trabajo futuro

Este proyecto tiene un propósito **académico y experimental**. Desde el punto de vista criptográfico riguroso conviene señalar las siguientes limitaciones actuales:

1. **Derivación de claves (KDF)**: la semilla de 64 bits se obtiene con una sola pasada de SHA-256 sin *salt* aleatoria por archivo ni función de estiramiento costosa en memoria/tiempo (como Argon2id o PBKDF2). Dos archivos cifrados con la misma contraseña reutilizarían el mismo keystream de Capa Externa.
2. **Espacio efectivo de semilla**: truncar el digest SHA-256 a 64 bits (`uint64_t seed`) limita la entropía efectiva de la expansión de clave a 64 bits.
3. **Autenticidad e integridad**: la etiqueta `"OK2A"` detecta errores de contraseña, pero **no** sustituye a un código de autenticación de mensajes (MAC) como HMAC-SHA256 o un cifrado autenticado (AEAD). Un atacante con acceso al texto cifrado podría alterar bits sin que un MAC verifique la integridad global del mensaje.
4. **Cabeceras de bloque**: dentro de la Capa Interna las longitudes `compact_lengths` se serializan sin cifrar (aunque quedan ocultas por la Capa Externa en modo v2 cifrado).
5. **Canales laterales**: la evaluación bit a bit de $S(x)$ y las ramas dependientes de datos no están diseñadas para ejecución en tiempo constante.

### Líneas de trabajo futuro
- Sustituir la derivación directa por **Argon2id** o **PBKDF2-HMAC-SHA256** con *salt* aleatoria de 128 bits almacenada en la cabecera del archivo.
- Ampliar la semilla interna al menos a 128–256 bits.
- Añadir verificación **HMAC-SHA256** (esquema *Encrypt-then-MAC*) sobre el criptograma y la cabecera.
- Ejecutar y documentar resultados sistemáticos de aleatoriedad estadística con **Dieharder** y **PractRand** usando [tests/test_prng.cpp](../tests/test_prng.cpp).

---

## Referencias

- Anashin, V., & Khrennikov, A. (2009). *Applied Algebraic Dynamics*. Walter de Gruyter.
- Koblitz, N. (1984). *p-adic Numbers, p-adic Analysis, and Zeta-Functions*. Springer.
- Huffman, D. A. (1952). A Method for the Construction of Minimum-Redundancy Codes. *Proceedings of the IRE*, 40(9), 1098–1101.
- Ziv, J., & Lempel, A. (1977). A Universal Algorithm for Sequential Data Compression. *IEEE Transactions on Information Theory*, 23(3), 337–343.
