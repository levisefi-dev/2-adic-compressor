#ifndef ABC_CIPHER_H
#define ABC_CIPHER_H

#include <stdint.h>

// --- Motor Criptográfico 2-ádico (Cifrador ABC) ---
typedef struct {
    uint32_t x;             // Estado 2-ádico no lineal
    uint64_t c;             // Estado lineal LCG (64 bits)
    uint64_t buffer;        // Buffer de keystream
    int available_bits;
    // Constantes topológicas de Kotomina derivadas de la clave
    uint32_t a0, b0, a1, b1, a2;
} ABC_Cipher;

// Inicializador y derivador de constantes (KDF con SHA-256)
void init_abc_from_password(ABC_Cipher* ctx, const char* password, const char* salt, uint32_t block_id);

// Siguiente salida de 32 bits de la órbita ABC filtrada
uint32_t abc_next(ABC_Cipher* ctx);

// Extractor de bits del keystream para cifrar centros Huffman y distancias LZ77
uint64_t get_cipher_bits(ABC_Cipher* ctx, int length);

#endif // ABC_CIPHER_H
