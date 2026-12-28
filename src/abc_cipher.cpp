#include "abc_cipher.h"
#include <openssl/evp.h>
#include <string>
#include <string.h>

// Derivación de semilla (KDF) basada en SHA-256 usando OpenSSL EVP API
static uint64_t derive_seed(const char* password, const char* salt, uint32_t block_id) {
    const char* safe_password = (password != nullptr) ? password : "";
    const char* safe_salt = (salt != nullptr) ? salt : "";

    // Concatenamos: Contraseña + Sal (Contexto) + ID de Bloque
    std::string data = std::string(safe_password) + std::string(safe_salt) + std::to_string(block_id);

    unsigned char hash[EVP_MAX_MD_SIZE];
    unsigned int hash_len = 0;
    EVP_Digest(data.c_str(), data.size(), hash, &hash_len, EVP_sha256(), nullptr);

    // Extraemos los primeros 64 bits del hash criptográfico
    uint64_t seed = 0;
    memcpy(&seed, hash, sizeof(uint64_t));
    return seed;
}

void init_abc_from_password(ABC_Cipher* ctx, const char* password, const char* salt, uint32_t block_id) {
    uint64_t seed = derive_seed(password, salt, block_id);

    #define EXPAND_KEY (seed = seed * 6364136223846793005ULL + 1ULL)
    ctx->c = EXPAND_KEY | 1ULL;
    ctx->x = (uint32_t)(EXPAND_KEY >> 32);

    ctx->a0 = (uint32_t)(EXPAND_KEY >> 32) | 1U;       // Impar
    ctx->b0 = (uint32_t)(EXPAND_KEY >> 32) & ~3U;      // Múltiplo de 4
    ctx->a1 = (uint32_t)(EXPAND_KEY >> 32) & ~3U;
    ctx->b1 = (uint32_t)(EXPAND_KEY >> 32) & ~3U;
    ctx->a2 = (uint32_t)(EXPAND_KEY >> 32) & ~3U;
    #undef EXPAND_KEY

    ctx->buffer = 0;
    ctx->available_bits = 0;
}

// Generador de la órbita (Algoritmo ABC con constantes dinámicas)
uint32_t abc_next(ABC_Cipher* ctx) {
    ctx->c = ctx->c * 6364136223846793005ULL + 1ULL;
    uint32_t c_l = (uint32_t)(ctx->c >> 32);
    uint32_t c_r = (uint32_t)(ctx->c & 0xFFFFFFFFU);

    uint32_t h_x = ((((ctx->x + ctx->a0) ^ ctx->b0) + ctx->a1) ^ ctx->b1) + ctx->a2;
    ctx->x = c_r + h_x;

    // Filtro de salida S(x) según Proposición 9.2
    uint32_t S_x = 1;
    for (int j = 0; j < 32; j++) {
        if ((ctx->x >> (31 - j)) & 1U) {
            S_x += (uint32_t)((2 * j + 1) << j);
        }
    }
    return S_x ^ c_l;
}

uint64_t get_cipher_bits(ABC_Cipher* ctx, int length) {
    uint64_t out_bits = 0;
    int bits_needed = length;
    int shift_offset = 0;

    while (bits_needed > 0) {
        if (ctx->available_bits == 0) {
            ctx->buffer = abc_next(ctx);
            ctx->available_bits = 32;
        }

        int take = (bits_needed < ctx->available_bits) ? bits_needed : ctx->available_bits;
        out_bits |= ((uint64_t)(ctx->buffer & ((1ULL << take) - 1ULL))) << shift_offset;

        if (take < 32) {
            ctx->buffer >>= take;
        } else {
            ctx->buffer = 0;
        }

        ctx->available_bits -= take;
        bits_needed -= take;
        shift_offset += take;
    }
    return out_bits;
}
