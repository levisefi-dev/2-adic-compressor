#ifndef COMPRESSOR_2ADIC_H
#define COMPRESSOR_2ADIC_H

#include <stdio.h>

// API de flujos (permite integrar cabeceras de contenedor sin copias temporales)
int compress_stream(FILE* in, FILE* out, const char* password, bool encrypt);
int decompress_stream(FILE* in, FILE* out, const char* password, bool encrypted);

// API de archivos (soporta modo plano y modo cifrado)
int compress_file(const char* input_filename, const char* output_filename, const char* password, bool encrypt = true);
int decompress_file(const char* input_filename, const char* output_filename, const char* password, bool encrypted = true);

#endif // COMPRESSOR_2ADIC_H
