#include "compressor_2adic.h"
#include "abc_cipher.h"
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// --- Constantes Globales ---
#define ALPHABET_SIZE 512               // 256 literales + 1 EOF + códigos de longitud
#define LITERAL_TOKENS 256              // Cantidad de bytes puros
#define END_OF_BLOCK   256              // ID reservado para cerrar el bloque
#define MATCH_OFFSET   257              // Inicio de registro de longitudes LZ77
#define WINDOW_SIZE 32768               // 2^15 (32 KB)
#define WINDOW_MASK (WINDOW_SIZE - 1)   // Máscara para la ventana circular
#define HASH_BITS 16                    // 2^16 = 65536 entradas
#define HASH_SIZE (1 << HASH_BITS)
#define HASH_MASK (HASH_SIZE - 1)
#define MIN_MATCH 3                     // Umbral mínimo de coincidencia
#define MAX_LOOKAHEAD 256               // Radio máximo de coincidencia
#define MAX_CHAIN_LENGTH 4096           // Límite de búsqueda en cadenas hash
#define FREQ_SMOOTHING 50               // Estabilización aditiva (Laplace)
#define EMPTY_POS ((size_t)-1)

// --- 1. Estructuras de Diccionario LZ77 ---
typedef struct {
    size_t head[HASH_SIZE];
    size_t prev[WINDOW_SIZE];
} LZ77Dict;

typedef struct {
    uint8_t is_match;
    uint16_t distance;
    uint16_t length;
    uint8_t literal;
} LZ77Token;

// --- 2. Escritura de Bits (LSB-first) ---
typedef struct {
    uint64_t buffer;
    int bit_count;
} BitWriter;

static void init_bit_writer(BitWriter* bw) {
    bw->buffer = 0;
    bw->bit_count = 0;
}

static void write_bits(BitWriter* bw, uint64_t code, int length, FILE* out) {
    bw->buffer |= (code << bw->bit_count);
    bw->bit_count += length;
    while (bw->bit_count >= 8) {
        fputc((int)(bw->buffer & 0xFFU), out);
        bw->buffer >>= 8;
        bw->bit_count -= 8;
    }
}

static void flush_bits(BitWriter* bw, FILE* out) {
    if (bw->bit_count > 0) {
        fputc((int)(bw->buffer & 0xFFU), out);
        bw->buffer = 0;
        bw->bit_count = 0;
    }
}

static void init_dict(LZ77Dict* dict) {
    for (int i = 0; i < HASH_SIZE; i++) {
        dict->head[i] = EMPTY_POS;
    }
}

static uint32_t calculate_hash(const uint8_t* data, size_t pos) {
    uint32_t h = ((uint32_t)data[pos] << 10) ^ ((uint32_t)data[pos + 1] << 5) ^ (uint32_t)data[pos + 2];
    return h & HASH_MASK;
}

static void find_longest_match_hashed(const uint8_t* data, size_t current_pos, size_t total_size,
                                      LZ77Dict* dict, uint16_t* best_dist, uint16_t* best_len) {
    *best_len = 0;
    *best_dist = 0;

    if (current_pos + MIN_MATCH > total_size) return;

    uint32_t hash_val = calculate_hash(data, current_pos);
    size_t match_pos = dict->head[hash_val];

    dict->prev[current_pos & WINDOW_MASK] = match_pos;
    dict->head[hash_val] = current_pos;

    if (match_pos == EMPTY_POS) return;

    size_t limit = (current_pos > WINDOW_SIZE) ? (current_pos - WINDOW_SIZE) : 0;
    size_t max_lookahead = (current_pos + MAX_LOOKAHEAD < total_size)
                           ? MAX_LOOKAHEAD : (total_size - current_pos);

    int chain_length = MAX_CHAIN_LENGTH;

    while (match_pos != EMPTY_POS && match_pos >= limit && chain_length-- > 0) {
        if (data[match_pos + *best_len] == data[current_pos + *best_len]) {
            size_t current_len = 0;
            while (current_len < max_lookahead &&
                   data[match_pos + current_len] == data[current_pos + current_len]) {
                current_len++;
            }
            if (current_len > *best_len) {
                *best_len = (uint16_t)current_len;
                *best_dist = (uint16_t)(current_pos - match_pos);
                if (*best_len == MAX_LOOKAHEAD) break;
            }
        }
        match_pos = dict->prev[match_pos & WINDOW_MASK];
    }
}

// --- 3. Árbol de Huffman y Centros 2-ádicos ---
typedef struct {
    int symbol;
    int freq;
    int left;
    int right;
} HuffNode;

typedef struct {
    int node_idx;
    int freq;
} HeapElement;

typedef struct {
    HeapElement data[ALPHABET_SIZE + 1];
    int size;
} MinHeap;

static void heap_push(MinHeap* h, int node_idx, int freq) {
    h->size++;
    int i = h->size;
    h->data[i].node_idx = node_idx;
    h->data[i].freq = freq;

    while (i > 1 && h->data[i].freq < h->data[i / 2].freq) {
        HeapElement temp = h->data[i];
        h->data[i] = h->data[i / 2];
        h->data[i / 2] = temp;
        i = i / 2;
    }
}

static HeapElement heap_pop(MinHeap* h) {
    HeapElement min_element = h->data[1];
    h->data[1] = h->data[h->size];
    h->size--;
    int i = 1;

    while (i * 2 <= h->size) {
        int child = i * 2;
        if (child + 1 <= h->size && h->data[child + 1].freq < h->data[child].freq) {
            child++;
        }
        if (h->data[i].freq <= h->data[child].freq) break;

        HeapElement temp = h->data[i];
        h->data[i] = h->data[child];
        h->data[child] = temp;
        i = child;
    }
    return min_element;
}

static void calculate_lengths(HuffNode* nodes, int node_idx, int current_depth, int* lengths) {
    if (nodes[node_idx].symbol != -1) {
        lengths[nodes[node_idx].symbol] = current_depth;
        return;
    }
    calculate_lengths(nodes, nodes[node_idx].left, current_depth + 1, lengths);
    calculate_lengths(nodes, nodes[node_idx].right, current_depth + 1, lengths);
}

static void generate_2adic_centers(const int* symbol_lengths, uint64_t* out_centers, int num_symbols) {
    int max_len = 0;
    for (int i = 0; i < num_symbols; i++) {
        if (symbol_lengths[i] > max_len) max_len = symbol_lengths[i];
    }

    uint64_t c = 0;
    int last_len = 0;
    int is_first = 1;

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
}

static uint64_t reverse_bits(uint64_t code, int length) {
    uint64_t rev = 0;
    for (int i = 0; i < length; i++) {
        rev = (rev << 1) | ((code >> i) & 1ULL);
    }
    return rev;
}

// --- 4. Orquestador de Compresión ---
int compress_stream(FILE* in, FILE* out, const char* password, bool encrypt) {
    if (!in || !out) return -1;

    long start_pos = ftell(in);
    if (start_pos < 0) return -1;
    if (fseek(in, 0, SEEK_END) != 0) return -1;
    long end_pos = ftell(in);
    if (end_pos < start_pos) return -1;
    if (fseek(in, start_pos, SEEK_SET) != 0) return -1;

    size_t total_size = (size_t)(end_pos - start_pos);
    if (total_size == 0) {
        // Flujo vacío: no emitimos bloques ni llamamos a malloc(0)
        return 0;
    }

    uint8_t* raw_data = (uint8_t*)malloc(total_size);
    if (!raw_data) return -1;

    size_t bytes_read = fread(raw_data, 1, total_size, in);
    if (bytes_read != total_size) {
        free(raw_data);
        return -1;
    }

    LZ77Dict* dict = (LZ77Dict*)malloc(sizeof(LZ77Dict));
    LZ77Token* block_tokens = (LZ77Token*)malloc(WINDOW_SIZE * sizeof(LZ77Token));
    if (!dict || !block_tokens) {
        free(raw_data);
        free(dict);
        free(block_tokens);
        return -1;
    }
    init_dict(dict);

    BitWriter bw;
    init_bit_writer(&bw);

    uint32_t block_id = 0;
    size_t current_pos = 0;

    while (current_pos < total_size) {
        size_t block_end = current_pos + WINDOW_SIZE;
        if (block_end > total_size) block_end = total_size;

        int is_last_block = (block_end == total_size) ? 1 : 0;

        // A. Bit de control topológico y alineación a byte
        write_bits(&bw, (uint64_t)is_last_block, 1, out);
        flush_bits(&bw, out);

        // B. Filtrado LZ77 local en [current_pos, block_end)
        size_t block_token_count = 0;
        size_t local_pos = current_pos;

        while (local_pos < block_end) {
            uint16_t best_dist = 0, best_len = 0;
            find_longest_match_hashed(raw_data, local_pos, total_size, dict, &best_dist, &best_len);

            if (best_len >= MIN_MATCH && local_pos + best_len > block_end) {
                best_len = (uint16_t)(block_end - local_pos);
            }

            LZ77Token t;
            if (best_len >= MIN_MATCH) {
                t.is_match = 1;
                t.distance = best_dist;
                t.length = best_len;
                t.literal = 0;
                local_pos += best_len;
            } else {
                t.is_match = 0;
                t.distance = 0;
                t.length = 0;
                t.literal = raw_data[local_pos];
                local_pos++;
            }
            block_tokens[block_token_count++] = t;
        }

        // C. Conteo de frecuencias local
        int frequencies[ALPHABET_SIZE] = {0};
        for (size_t i = 0; i < block_token_count; i++) {
            if (block_tokens[i].is_match == 0) {
                frequencies[block_tokens[i].literal]++;
            } else {
                int sym_id = MATCH_OFFSET + (block_tokens[i].length - MIN_MATCH);
                if (sym_id < ALPHABET_SIZE) frequencies[sym_id]++;
            }
        }
        frequencies[END_OF_BLOCK] = 1;

        // D. Construcción del árbol de Huffman local
        int lengths[ALPHABET_SIZE] = {0};
        HuffNode huff_tree[ALPHABET_SIZE * 2];
        int node_count = 0;
        MinHeap heap;
        heap.size = 0;

        for (int i = 0; i < ALPHABET_SIZE; i++) {
            if (frequencies[i] > 0) {
                frequencies[i] += FREQ_SMOOTHING;
                huff_tree[node_count].symbol = i;
                huff_tree[node_count].freq = frequencies[i];
                huff_tree[node_count].left = -1;
                huff_tree[node_count].right = -1;
                heap_push(&heap, node_count, frequencies[i]);
                node_count++;
            }
        }

        if (heap.size == 1) {
            lengths[huff_tree[heap.data[1].node_idx].symbol] = 1;
        } else if (heap.size > 1) {
            while (heap.size > 1) {
                HeapElement left = heap_pop(&heap);
                HeapElement right = heap_pop(&heap);
                huff_tree[node_count].symbol = -1;
                huff_tree[node_count].freq = left.freq + right.freq;
                huff_tree[node_count].left = left.node_idx;
                huff_tree[node_count].right = right.node_idx;
                heap_push(&heap, node_count, huff_tree[node_count].freq);
                node_count++;
            }
            HeapElement root = heap_pop(&heap);
            calculate_lengths(huff_tree, root.node_idx, 0, lengths);
        }

        // E. Generación algebraica de centros 2-ádicos
        uint64_t centers[ALPHABET_SIZE] = {0};
        generate_2adic_centers(lengths, centers, ALPHABET_SIZE);

        for (int i = 0; i < ALPHABET_SIZE; i++) {
            if (lengths[i] > 0) {
                centers[i] = reverse_bits(centers[i], lengths[i]);
            }
        }

        // F. Cabecera topológica del bloque (mapa de longitudes)
        uint8_t compact_lengths[ALPHABET_SIZE] = {0};
        for (int i = 0; i < ALPHABET_SIZE; i++) {
            if (lengths[i] > 64) {
                free(raw_data);
                free(block_tokens);
                free(dict);
                return -1;
            }
            compact_lengths[i] = (uint8_t)lengths[i];
        }
        if (fwrite(compact_lengths, 1, ALPHABET_SIZE, out) != ALPHABET_SIZE) {
            free(raw_data);
            free(block_tokens);
            free(dict);
            return -1;
        }

        // G. Inicializar cifrador únicamente si el modo cifrado está activo
        ABC_Cipher cipher;
        ABC_Cipher* cipher_ptr = nullptr;
        if (encrypt) {
            init_abc_from_password(&cipher, password, "CapaInterna_2Adica", block_id);
            cipher_ptr = &cipher;
        }

        // H. Escritura de tokens
        for (size_t i = 0; i < block_token_count; i++) {
            int symbol_id = (block_tokens[i].is_match == 0)
                            ? block_tokens[i].literal
                            : MATCH_OFFSET + (block_tokens[i].length - MIN_MATCH);

            uint64_t code_to_write = centers[symbol_id];
            if (cipher_ptr != nullptr) {
                uint64_t center_keystream = 0;
                for (int k = 0; k < lengths[symbol_id]; k++) {
                    center_keystream |= ((uint64_t)get_cipher_bits(cipher_ptr, 1) << k);
                }
                code_to_write ^= center_keystream;
            }
            write_bits(&bw, code_to_write, lengths[symbol_id], out);

            if (block_tokens[i].is_match == 1) {
                uint64_t dist_to_write = block_tokens[i].distance;
                if (cipher_ptr != nullptr) {
                    dist_to_write ^= get_cipher_bits(cipher_ptr, 16);
                }
                write_bits(&bw, dist_to_write, 16, out);
            }
        }

        // I. Cierre del bloque
        uint64_t eof_code = centers[END_OF_BLOCK];
        if (cipher_ptr != nullptr) {
            uint64_t eof_keystream = 0;
            for (int k = 0; k < lengths[END_OF_BLOCK]; k++) {
                eof_keystream |= ((uint64_t)get_cipher_bits(cipher_ptr, 1) << k);
            }
            eof_code ^= eof_keystream;
        }
        write_bits(&bw, eof_code, lengths[END_OF_BLOCK], out);

        current_pos = local_pos;
        block_id++;
    }

    flush_bits(&bw, out);
    free(raw_data);
    free(block_tokens);
    free(dict);
    return ferror(out) ? -1 : 0;
}

int compress_file(const char* input_filename, const char* output_filename, const char* password, bool encrypt) {
    if (!input_filename || !output_filename) return -1;
    FILE* in = fopen(input_filename, "rb");
    if (!in) return -1;
    FILE* out = fopen(output_filename, "wb");
    if (!out) {
        fclose(in);
        return -1;
    }

    int rc = compress_stream(in, out, password, encrypt);
    fclose(in);
    if (fclose(out) != 0) rc = -1;
    return rc;
}

// --- 5. Lector de Bits y Decodificación ---
typedef struct {
    uint64_t buffer;
    int bit_count;
    FILE* in;
} BitReader;

static void init_bit_reader(BitReader* br, FILE* in) {
    br->buffer = 0;
    br->bit_count = 0;
    br->in = in;
}

static int read_bit(BitReader* br) {
    if (br->bit_count == 0) {
        int c = fgetc(br->in);
        if (c == EOF) return -1;
        br->buffer = (uint64_t)c;
        br->bit_count = 8;
    }
    int bit = (int)(br->buffer & 1ULL);
    br->buffer >>= 1;
    br->bit_count--;
    return bit;
}

static int read_bits_checked(BitReader* br, int num_bits, uint32_t* out_value) {
    uint32_t value = 0;
    for (int i = 0; i < num_bits; i++) {
        int b = read_bit(br);
        if (b == -1) return -1;
        value |= ((uint32_t)b << i);
    }
    *out_value = value;
    return 0;
}

static int decode_symbol(BitReader* br, const uint64_t* rev_centers, const int* lengths,
                         int num_symbols, ABC_Cipher* cipher) {
    uint64_t current_code = 0;
    int current_len = 0;

    while (1) {
        int bit = read_bit(br);
        if (bit == -1) return -1;

        int plain_bit = bit;
        if (cipher != nullptr) {
            int key_bit = (int)get_cipher_bits(cipher, 1);
            plain_bit = bit ^ key_bit;
        }

        current_code |= ((uint64_t)plain_bit << current_len);
        current_len++;

        for (int i = 0; i < num_symbols; i++) {
            if (lengths[i] == current_len && rev_centers[i] == current_code) {
                return i;
            }
        }

        if (current_len > 64) return -1;
    }
}

int decompress_stream(FILE* in, FILE* out, const char* password, bool encrypted) {
    if (!in || !out) return -1;

    uint8_t window[WINDOW_SIZE] = {0};
    size_t window_pos = 0;
    uint32_t block_id = 0;

    BitReader br;
    init_bit_reader(&br, in);

    while (1) {
        // A. Bit de control topológico (si está en EOF en el bloque 0, es archivo vacío válido)
        int is_last_block = read_bit(&br);
        if (is_last_block == -1) {
            if (block_id == 0) return 0;
            return -1;
        }

        // Alineación simétrica a byte
        br.bit_count = 0;
        br.buffer = 0;

        // B. Leer mapa de longitudes del bloque
        int lengths[ALPHABET_SIZE] = {0};
        uint8_t compact_lengths[ALPHABET_SIZE] = {0};

        if (fread(compact_lengths, 1, ALPHABET_SIZE, in) != ALPHABET_SIZE) {
            return -1;
        }

        int active_symbols = 0;
        for (int i = 0; i < ALPHABET_SIZE; i++) {
            if (compact_lengths[i] > 64) {
                return -1;
            }
            lengths[i] = (int)compact_lengths[i];
            if (lengths[i] > 0) active_symbols++;
        }
        if (active_symbols == 0 || lengths[END_OF_BLOCK] == 0) {
            return -1;
        }

        // C. Regenerar centros 2-ádicos
        uint64_t centers[ALPHABET_SIZE] = {0};
        generate_2adic_centers(lengths, centers, ALPHABET_SIZE);

        for (int i = 0; i < ALPHABET_SIZE; i++) {
            if (lengths[i] > 0) {
                centers[i] = reverse_bits(centers[i], lengths[i]);
            }
        }

        // D. Inicializar descifrador únicamente si el flujo está cifrado
        ABC_Cipher cipher;
        ABC_Cipher* cipher_ptr = nullptr;
        if (encrypted) {
            init_abc_from_password(&cipher, password, "CapaInterna_2Adica", block_id);
            cipher_ptr = &cipher;
        }

        // E. Expansión de símbolos del bloque
        while (1) {
            int sym = decode_symbol(&br, centers, lengths, ALPHABET_SIZE, cipher_ptr);
            if (sym < 0 || sym >= ALPHABET_SIZE) {
                return -1;
            }

            if (sym == END_OF_BLOCK) {
                break;
            }

            if (sym < END_OF_BLOCK) {
                uint8_t byte = (uint8_t)sym;
                if (fputc(byte, out) == EOF) return -1;
                window[window_pos & WINDOW_MASK] = byte;
                window_pos++;
            } else {
                int match_len = (sym - MATCH_OFFSET) + MIN_MATCH;
                if (match_len < MIN_MATCH || match_len > MAX_LOOKAHEAD) {
                    return -1;
                }

                uint32_t raw_dist = 0;
                if (read_bits_checked(&br, 16, &raw_dist) != 0) {
                    return -1;
                }

                uint32_t dist_u = raw_dist;
                if (cipher_ptr != nullptr) {
                    dist_u ^= (uint32_t)get_cipher_bits(cipher_ptr, 16);
                }

                if (dist_u == 0 || dist_u > WINDOW_SIZE || (size_t)dist_u > window_pos) {
                    return -1;
                }

                for (int i = 0; i < match_len; i++) {
                    uint8_t historic_byte = window[(window_pos - (size_t)dist_u) & WINDOW_MASK];
                    if (fputc(historic_byte, out) == EOF) return -1;
                    window[window_pos & WINDOW_MASK] = historic_byte;
                    window_pos++;
                }
            }
        }

        if (is_last_block) {
            break;
        }
        block_id++;
    }

    return ferror(out) ? -1 : 0;
}

int decompress_file(const char* input_filename, const char* output_filename, const char* password, bool encrypted) {
    if (!input_filename || !output_filename) return -1;
    FILE* in = fopen(input_filename, "rb");
    if (!in) return -1;
    FILE* out = fopen(output_filename, "wb");
    if (!out) {
        fclose(in);
        return -1;
    }

    int rc = decompress_stream(in, out, password, encrypted);
    fclose(in);
    if (fclose(out) != 0) rc = -1;
    return rc;
}
