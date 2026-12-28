#include <iostream>
#include "abc_cipher.h"

int main() {
    // Acelerar la salida binaria en C++ para no asfixiar a dieharder
    std::ios_base::sync_with_stdio(false);
    std::cin.tie(NULL);

    ABC_Cipher cipher;

    // Invocamos la derivación topológica usando una contraseña y sal explícita
    // El bloque 0 es nuestro sujeto de prueba
    init_abc_from_password(&cipher, "PruebaDieharder2026", "DieharderSalt", 0);

    // Bucle infinito: Dieharder cerrará el flujo cuando termine su análisis
    while (true) {
        uint32_t rand_val = abc_next(&cipher);
        std::cout.write(reinterpret_cast<const char*>(&rand_val), sizeof(rand_val));
    }

    return 0;
}
