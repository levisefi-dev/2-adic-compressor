#include <iostream>
#include <filesystem>
#include <string>
#include <cstring>
#include <cstdio>
#include <cstdint>
#include <chrono>
#include <random>
#include "compressor_2adic.h"
#include "abc_cipher.h"

#ifdef _WIN32
#include <process.h>
#define GET_PID() _getpid()
#else
#include <unistd.h>
#define GET_PID() getpid()
#endif

namespace fs = std::filesystem;

static constexpr const char* APP_VERSION = "Archivero 2-Adico v2.0.0";
static constexpr uint8_t CONTAINER_MAGIC[4] = {'L', 'Z', '2', 'A'};
static constexpr uint8_t CONTAINER_VERSION = 0x02;
static constexpr uint8_t FLAG_PLAIN = 0x00;
static constexpr uint8_t FLAG_ENCRYPTED = 0x01;
static constexpr size_t HEADER_SIZE = 8;
static constexpr uint8_t VERIFY_TAG[4] = {'O', 'K', '2', 'A'};

// Códigos de salida consistentes
static constexpr int EXIT_OK = 0;
static constexpr int EXIT_ERR = 1;
static constexpr int EXIT_AUTH_ERR = 2;

static FILE* open_file_path(const fs::path& path, const char* mode) {
#ifdef _WIN32
    std::wstring wmode(mode, mode + strlen(mode));
    return _wfopen(path.c_str(), wmode.c_str());
#else
    return fopen(path.c_str(), mode);
#endif
}

// Temporal único en el directorio temporal del sistema con limpieza RAII
class TempFile {
public:
    explicit TempFile(const std::string& prefix) {
        std::random_device rd;
        auto now = std::chrono::high_resolution_clock::now().time_since_epoch().count();
        std::string name = prefix + "_" + std::to_string(GET_PID()) + "_"
                         + std::to_string(now) + "_" + std::to_string(rd()) + ".tmp";
        path_ = fs::temp_directory_path() / name;
    }

    ~TempFile() {
        std::error_code ec;
        if (!path_.empty() && fs::exists(path_, ec)) {
            fs::remove(path_, ec);
        }
    }

    TempFile(const TempFile&) = delete;
    TempFile& operator=(const TempFile&) = delete;

    const fs::path& path() const { return path_; }

private:
    fs::path path_;
};

static bool write_v2_header(FILE* out, uint8_t flags) {
    uint8_t header[HEADER_SIZE] = {
        CONTAINER_MAGIC[0], CONTAINER_MAGIC[1], CONTAINER_MAGIC[2], CONTAINER_MAGIC[3],
        CONTAINER_VERSION, flags, 0x00, 0x00
    };
    return fwrite(header, 1, HEADER_SIZE, out) == HEADER_SIZE;
}

static bool has_v2_header(const uint8_t header[HEADER_SIZE]) {
    return memcmp(header, CONTAINER_MAGIC, 4) == 0 && header[4] == CONTAINER_VERSION;
}

// Aplica o retira la capa externa (XOR con keystream ABC "CapaExterna_Final")
static bool apply_outer_shield_streams(FILE* in, FILE* out, const std::string& password) {
    if (!in || !out) return false;

    ABC_Cipher shield;
    init_abc_from_password(&shield, password.c_str(), "CapaExterna_Final", 0);

    uint8_t buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        for (size_t i = 0; i < n; i++) {
            uint8_t key_byte = (uint8_t)get_cipher_bits(&shield, 8);
            buf[i] ^= key_byte;
        }
        if (fwrite(buf, 1, n, out) != n) {
            return false;
        }
    }
    return ferror(in) == 0 && ferror(out) == 0;
}

static void print_help() {
    std::cout << APP_VERSION << "\n"
              << "Compresor topologico 2-adico (LZ77 + Huffman canonico en Z_2) y cifrador ABC de doble capa.\n\n"
              << "Uso:\n"
              << "  archivero --compress   <entrada> <salida>            Solo comprimir (formato .lz2 v2 plano)\n"
              << "  archivero --encrypt    <entrada> <salida> <password> Comprimir y cifrar (doble capa ABC)\n"
              << "  archivero --decompress <entrada> <salida> [password] Extraer (auto-detecta plano, cifrado o legacy v1)\n"
              << "  archivero --inspect    <entrada>                     Inspecciona el tipo de archivo\n"
              << "  archivero --version                                  Muestra la version\n"
              << "  archivero --help                                     Muestra esta ayuda\n\n"
              << "Codigos de salida:\n"
              << "  0  Exito\n"
              << "  1  Error de uso, E/S o archivo corrupto\n"
              << "  2  Contrasena requerida o incorrecta\n";
}

static int cmd_inspect(const fs::path& input_path) {
    FILE* in = open_file_path(input_path, "rb");
    if (!in) {
        std::cout << "INVALID\n";
        return EXIT_ERR;
    }

    if (fseek(in, 0, SEEK_END) != 0) {
        fclose(in);
        std::cout << "INVALID\n";
        return EXIT_ERR;
    }
    long file_size = ftell(in);
    if (fseek(in, 0, SEEK_SET) != 0) {
        fclose(in);
        std::cout << "INVALID\n";
        return EXIT_ERR;
    }

    if (file_size >= (long)HEADER_SIZE) {
        uint8_t header[HEADER_SIZE] = {0};
        if (fread(header, 1, HEADER_SIZE, in) == HEADER_SIZE && has_v2_header(header)) {
            fclose(in);
            if (header[5] == FLAG_PLAIN) {
                std::cout << "LZ2_PLAIN\n";
                return EXIT_OK;
            }
            if (header[5] == FLAG_ENCRYPTED) {
                std::cout << "LZ2_ENCRYPTED\n";
                return EXIT_OK;
            }
            std::cout << "INVALID\n";
            return EXIT_ERR;
        }
    }

    fclose(in);
    // Archivos legacy v1 no tienen cabecera magic; un bloque v1 mínimo tiene >= 514 bytes
    if (file_size >= 514) {
        std::cout << "LEGACY_ENCRYPTED\n";
        return EXIT_OK;
    }

    std::cout << "INVALID\n";
    return EXIT_ERR;
}

static int cmd_compress_plain(const fs::path& input_path, const fs::path& output_path) {
    FILE* in = open_file_path(input_path, "rb");
    if (!in) {
        std::cerr << "Error: No se pudo abrir el archivo de entrada.\n";
        return EXIT_ERR;
    }
    FILE* out = open_file_path(output_path, "wb");
    if (!out) {
        fclose(in);
        std::cerr << "Error: No se pudo crear el archivo de salida.\n";
        return EXIT_ERR;
    }

    if (!write_v2_header(out, FLAG_PLAIN)) {
        fclose(in);
        fclose(out);
        std::cerr << "Error: No se pudo escribir la cabecera .lz2.\n";
        return EXIT_ERR;
    }

    int rc = compress_stream(in, out, nullptr, false);
    fclose(in);
    if (fclose(out) != 0) rc = -1;

    if (rc != 0) {
        std::error_code ec;
        fs::remove(output_path, ec);
        std::cerr << "Error durante la compresion 2-adica.\n";
        return EXIT_ERR;
    }
    return EXIT_OK;
}

static int cmd_encrypt(const fs::path& input_path, const fs::path& output_path, const std::string& password) {
    if (password.empty()) {
        std::cerr << "Error: La contrasena no puede estar vacia en modo cifrado.\n";
        return EXIT_AUTH_ERR;
    }

    TempFile temp("arch2a_enc");

    // Fase 1: Tag de verificación + Compresión con Capa Interna
    FILE* in = open_file_path(input_path, "rb");
    if (!in) {
        std::cerr << "Error: No se pudo abrir el archivo de entrada.\n";
        return EXIT_ERR;
    }
    FILE* tmp_out = open_file_path(temp.path(), "wb");
    if (!tmp_out) {
        fclose(in);
        std::cerr << "Error: No se pudo crear el archivo temporal.\n";
        return EXIT_ERR;
    }

    if (fwrite(VERIFY_TAG, 1, sizeof(VERIFY_TAG), tmp_out) != sizeof(VERIFY_TAG)) {
        fclose(in);
        fclose(tmp_out);
        std::cerr << "Error: No se pudo escribir la etiqueta de verificacion.\n";
        return EXIT_ERR;
    }

    int rc = compress_stream(in, tmp_out, password.c_str(), true);
    fclose(in);
    if (fclose(tmp_out) != 0) rc = -1;
    if (rc != 0) {
        std::cerr << "Error en la compresion y difusion interna.\n";
        return EXIT_ERR;
    }

    // Fase 2: Cabecera v2 en claro + Capa Externa (Escudo 2-ádico)
    FILE* tmp_in = open_file_path(temp.path(), "rb");
    if (!tmp_in) {
        std::cerr << "Error: No se pudo leer el archivo temporal.\n";
        return EXIT_ERR;
    }
    FILE* out = open_file_path(output_path, "wb");
    if (!out) {
        fclose(tmp_in);
        std::cerr << "Error: No se pudo crear el archivo de salida.\n";
        return EXIT_ERR;
    }

    bool ok = write_v2_header(out, FLAG_ENCRYPTED) && apply_outer_shield_streams(tmp_in, out, password);
    fclose(tmp_in);
    if (fclose(out) != 0) ok = false;

    if (!ok) {
        std::error_code ec;
        fs::remove(output_path, ec);
        std::cerr << "Error al aplicar la capa externa de cifrado.\n";
        return EXIT_ERR;
    }

    return EXIT_OK;
}

static int cmd_decompress(const fs::path& input_path, const fs::path& output_path,
                          const std::string& password, bool has_password) {
    FILE* in = open_file_path(input_path, "rb");
    if (!in) {
        std::cerr << "Error: No se pudo abrir el archivo de entrada.\n";
        return EXIT_ERR;
    }

    uint8_t header[HEADER_SIZE] = {0};
    size_t read_hdr = fread(header, 1, HEADER_SIZE, in);

    // Caso A & B: Contenedor .lz2 v2
    if (read_hdr == HEADER_SIZE && has_v2_header(header)) {
        uint8_t flags = header[5];

        if (flags == FLAG_PLAIN) {
            // Caso A: Solo comprimido (no requiere contraseña)
            FILE* out = open_file_path(output_path, "wb");
            if (!out) {
                fclose(in);
                std::cerr << "Error: No se pudo crear el archivo de salida.\n";
                return EXIT_ERR;
            }
            int rc = decompress_stream(in, out, nullptr, false);
            fclose(in);
            if (fclose(out) != 0) rc = -1;
            if (rc != 0) {
                std::error_code ec;
                fs::remove(output_path, ec);
                std::cerr << "Error: Archivo comprimido corrupto o incompleto.\n";
                return EXIT_ERR;
            }
            return EXIT_OK;
        }

        if (flags == FLAG_ENCRYPTED) {
            // Caso B: Comprimido y cifrado (doble capa)
            if (!has_password || password.empty()) {
                fclose(in);
                std::cerr << "Error: Este archivo esta cifrado y requiere contrasena.\n";
                return EXIT_AUTH_ERR;
            }

            TempFile temp("arch2a_dec");
            FILE* tmp_out = open_file_path(temp.path(), "wb");
            if (!tmp_out) {
                fclose(in);
                std::cerr << "Error: No se pudo crear el archivo temporal.\n";
                return EXIT_ERR;
            }

            bool shield_ok = apply_outer_shield_streams(in, tmp_out, password);
            fclose(in);
            if (fclose(tmp_out) != 0) shield_ok = false;
            if (!shield_ok) {
                std::cerr << "Error al retirar la capa externa.\n";
                return EXIT_ERR;
            }

            FILE* tmp_in = open_file_path(temp.path(), "rb");
            if (!tmp_in) {
                std::cerr << "Error: No se pudo leer el archivo temporal.\n";
                return EXIT_ERR;
            }

            uint8_t tag[sizeof(VERIFY_TAG)] = {0};
            if (fread(tag, 1, sizeof(tag), tmp_in) != sizeof(tag) ||
                memcmp(tag, VERIFY_TAG, sizeof(VERIFY_TAG)) != 0) {
                fclose(tmp_in);
                std::cerr << "Contrasena incorrecta o archivo corrupto.\n";
                return EXIT_AUTH_ERR;
            }

            FILE* out = open_file_path(output_path, "wb");
            if (!out) {
                fclose(tmp_in);
                std::cerr << "Error: No se pudo crear el archivo de salida.\n";
                return EXIT_ERR;
            }

            int rc = decompress_stream(tmp_in, out, password.c_str(), true);
            fclose(tmp_in);
            if (fclose(out) != 0) rc = -1;
            if (rc != 0) {
                std::error_code ec;
                fs::remove(output_path, ec);
                std::cerr << "Contrasena incorrecta o archivo corrupto.\n";
                return EXIT_AUTH_ERR;
            }
            return EXIT_OK;
        }

        fclose(in);
        std::cerr << "Error: Bandera de contenedor .lz2 no soportada.\n";
        return EXIT_ERR;
    }

    // Caso C: Compatibilidad legacy v1 (sin cabecera LZ2A, cifrado completo)
    if (read_hdr == 0) {
        fclose(in);
        std::cerr << "Error: El archivo de entrada esta vacio o es invalido.\n";
        return EXIT_ERR;
    }
    if (!has_password || password.empty()) {
        fclose(in);
        std::cerr << "Error: Archivo legacy cifrado; se requiere contrasena.\n";
        return EXIT_AUTH_ERR;
    }
    if (fseek(in, 0, SEEK_SET) != 0) {
        fclose(in);
        std::cerr << "Error al reposicionar el flujo de entrada.\n";
        return EXIT_ERR;
    }

    TempFile temp("arch2a_legacy");
    FILE* tmp_out = open_file_path(temp.path(), "wb");
    if (!tmp_out) {
        fclose(in);
        std::cerr << "Error: No se pudo crear el archivo temporal.\n";
        return EXIT_ERR;
    }

    bool shield_ok = apply_outer_shield_streams(in, tmp_out, password);
    fclose(in);
    if (fclose(tmp_out) != 0) shield_ok = false;
    if (!shield_ok) {
        std::cerr << "Error al retirar el escudo legacy.\n";
        return EXIT_ERR;
    }

    FILE* tmp_in = open_file_path(temp.path(), "rb");
    if (!tmp_in) {
        std::cerr << "Error: No se pudo leer el archivo temporal.\n";
        return EXIT_ERR;
    }
    FILE* out = open_file_path(output_path, "wb");
    if (!out) {
        fclose(tmp_in);
        std::cerr << "Error: No se pudo crear el archivo de salida.\n";
        return EXIT_ERR;
    }

    int rc = decompress_stream(tmp_in, out, password.c_str(), true);
    fclose(tmp_in);
    if (fclose(out) != 0) rc = -1;
    if (rc != 0) {
        std::error_code ec;
        fs::remove(output_path, ec);
        std::cerr << "Contrasena incorrecta o archivo corrupto.\n";
        return EXIT_AUTH_ERR;
    }
    return EXIT_OK;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        print_help();
        return EXIT_ERR;
    }

    std::string mode = argv[1];

    if (mode == "--version" || mode == "-v") {
        std::cout << APP_VERSION << "\n";
        return EXIT_OK;
    }
    if (mode == "--help" || mode == "-h") {
        print_help();
        return EXIT_OK;
    }
    if (mode == "--inspect") {
        if (argc != 3) {
            std::cerr << "Uso: archivero --inspect <entrada>\n";
            return EXIT_ERR;
        }
        return cmd_inspect(fs::path(argv[2]));
    }
    if (mode == "--compress") {
        if (argc != 4) {
            std::cerr << "Uso: archivero --compress <entrada> <salida>\n";
            return EXIT_ERR;
        }
        return cmd_compress_plain(fs::path(argv[2]), fs::path(argv[3]));
    }
    if (mode == "--encrypt") {
        if (argc != 5) {
            std::cerr << "Uso: archivero --encrypt <entrada> <salida> <password>\n";
            return EXIT_ERR;
        }
        return cmd_encrypt(fs::path(argv[2]), fs::path(argv[3]), argv[4]);
    }
    if (mode == "--decompress") {
        if (argc < 4 || argc > 5) {
            std::cerr << "Uso: archivero --decompress <entrada> <salida> [password]\n";
            return EXIT_ERR;
        }
        bool has_password = (argc == 5);
        std::string password = has_password ? argv[4] : "";
        return cmd_decompress(fs::path(argv[2]), fs::path(argv[3]), password, has_password);
    }

    std::cerr << "Modo no reconocido: " << mode << "\n";
    std::cerr << "Ejecuta 'archivero --help' para ver las opciones disponibles.\n";
    return EXIT_ERR;
}
