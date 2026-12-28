#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include "compressor_2adic.h"

namespace fs = std::filesystem;

static int failures = 0;

static void check(bool condition, const std::string& label) {
    if (condition) {
        std::cout << "[PASS] " << label << "\n";
    } else {
        std::cerr << "[FAIL] " << label << "\n";
        failures++;
    }
}

static std::vector<uint8_t> read_all(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(ifs)),
                                 std::istreambuf_iterator<char>());
}

static void write_all(const fs::path& p, const std::vector<uint8_t>& data) {
    std::ofstream ofs(p, std::ios::binary);
    ofs.write(reinterpret_cast<const char*>(data.data()), (std::streamsize)data.size());
}

static std::string run_cli_capture(const std::string& cmd, int& exit_code) {
    std::string full_cmd = cmd + " 2>&1";
#ifdef _WIN32
    // Windows cmd.exe requiere comillas exteriores cuando el comando empieza con comillas
    full_cmd = "\"" + full_cmd + "\"";
    FILE* pipe = _popen(full_cmd.c_str(), "r");
#else
    FILE* pipe = popen(full_cmd.c_str(), "r");
#endif
    if (!pipe) {
        exit_code = -1;
        return "";
    }
    std::string output;
    char buffer[256];
    while (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
        output += buffer;
    }
#ifdef _WIN32
    exit_code = _pclose(pipe);
#else
    int status = pclose(pipe);
    exit_code = (status >> 8) & 0xFF;
#endif
    while (!output.empty() && (output.back() == '\n' || output.back() == '\r')) {
        output.pop_back();
    }
    return output;
}

int main(int argc, char* argv[]) {
    fs::path temp_dir = fs::temp_directory_path() / "archivero2adic_tests";
    std::error_code ec;
    fs::remove_all(temp_dir, ec);
    fs::create_directories(temp_dir, ec);

    // 1. Texto repetitivo en modo plano (debe comprimirse y ser idéntico)
    {
        std::string text;
        for (int i = 0; i < 400; i++) {
            text += "Topologia 2-adica y compresion LZ77 con centros ultrametricos en Z_2!\n";
        }
        std::vector<uint8_t> orig(text.begin(), text.end());
        fs::path p_in = temp_dir / "text.txt";
        fs::path p_cmp = temp_dir / "text.raw.lz2";
        fs::path p_out = temp_dir / "text.dec.txt";
        write_all(p_in, orig);

        int rc_c = compress_file(p_in.string().c_str(), p_cmp.string().c_str(), nullptr, false);
        int rc_d = decompress_file(p_cmp.string().c_str(), p_out.string().c_str(), nullptr, false);
        check(rc_c == 0 && rc_d == 0, "Texto repetitivo plano: return codes OK");
        check(read_all(p_out) == orig, "Texto repetitivo plano: igualdad byte a byte");
        check(fs::file_size(p_cmp) < orig.size(), "Texto repetitivo plano: reduccion de tamano");
    }

    // 2. Archivo binario heterogéneo multi-bloque (>80 KB, >2 bloques de 32 KB)
    {
        std::vector<uint8_t> orig(90000);
        uint32_t state = 0x12345678U;
        for (size_t i = 0; i < orig.size(); i++) {
            if ((i % 256) < 96) {
                orig[i] = static_cast<uint8_t>(i % 17); // Patrón repetitivo
            } else {
                state = state * 1664525U + 1013904223U;
                orig[i] = static_cast<uint8_t>(state >> 24); // Sección pseudoaleatoria
            }
        }
        fs::path p_in = temp_dir / "multi.bin";
        fs::path p_plain = temp_dir / "multi.plain.lz2";
        fs::path p_plain_out = temp_dir / "multi.plain.dec.bin";
        fs::path p_enc = temp_dir / "multi.enc.lz2";
        fs::path p_enc_out = temp_dir / "multi.enc.dec.bin";
        write_all(p_in, orig);

        int rc1 = compress_file(p_in.string().c_str(), p_plain.string().c_str(), nullptr, false);
        int rc2 = decompress_file(p_plain.string().c_str(), p_plain_out.string().c_str(), nullptr, false);
        check(rc1 == 0 && rc2 == 0 && read_all(p_plain_out) == orig,
              "Multi-bloque heterogeneo (90 KB) modo plano");

        int rc3 = compress_file(p_in.string().c_str(), p_enc.string().c_str(), "ClaveSegura#2026", true);
        int rc4 = decompress_file(p_enc.string().c_str(), p_enc_out.string().c_str(), "ClaveSegura#2026", true);
        check(rc3 == 0 && rc4 == 0 && read_all(p_enc_out) == orig,
              "Multi-bloque heterogeneo (90 KB) modo cifrado");
    }

    // 3. Archivo de un solo símbolo repetido (prueba caso heap.size == 1)
    {
        std::vector<uint8_t> orig(1024, 'A');
        fs::path p_in = temp_dir / "single.bin";
        fs::path p_cmp = temp_dir / "single.lz2";
        fs::path p_out = temp_dir / "single.dec.bin";
        write_all(p_in, orig);

        int rc_c = compress_file(p_in.string().c_str(), p_cmp.string().c_str(), nullptr, false);
        int rc_d = decompress_file(p_cmp.string().c_str(), p_out.string().c_str(), nullptr, false);
        check(rc_c == 0 && rc_d == 0 && read_all(p_out) == orig,
              "Simbolo unico repetido (1024x 'A') modo plano");
    }

    // 4. Archivo vacío (0 bytes) en ambos modos
    {
        std::vector<uint8_t> empty;
        fs::path p_in = temp_dir / "empty.bin";
        fs::path p_p = temp_dir / "empty.plain.lz2";
        fs::path p_po = temp_dir / "empty.plain.dec";
        fs::path p_e = temp_dir / "empty.enc.lz2";
        fs::path p_eo = temp_dir / "empty.enc.dec";
        write_all(p_in, empty);

        int rc1 = compress_file(p_in.string().c_str(), p_p.string().c_str(), nullptr, false);
        int rc2 = decompress_file(p_p.string().c_str(), p_po.string().c_str(), nullptr, false);
        check(rc1 == 0 && rc2 == 0 && read_all(p_po).empty(),
              "Archivo vacio (0 bytes) modo plano");

        int rc3 = compress_file(p_in.string().c_str(), p_e.string().c_str(), "PassVacia", true);
        int rc4 = decompress_file(p_e.string().c_str(), p_eo.string().c_str(), "PassVacia", true);
        check(rc3 == 0 && rc4 == 0 && read_all(p_eo).empty(),
              "Archivo vacio (0 bytes) modo cifrado");
    }

    // 5. Pruebas de integración del binario CLI (si se pasa la ruta en argv[1])
    if (argc >= 2) {
        std::string exe = "\"" + std::string(argv[1]) + "\"";
        std::string msg = "Prueba CLI v2.0.0 - Archivero 2-Adico! ";
        std::string payload;
        for (int i = 0; i < 1200; i++) payload += msg;
        std::vector<uint8_t> orig(payload.begin(), payload.end());

        fs::path p_in = temp_dir / "cli_in.txt";
        fs::path p_plain = temp_dir / "cli_plain.lz2";
        fs::path p_plain_dec = temp_dir / "cli_plain_dec.txt";
        fs::path p_enc = temp_dir / "cli_enc.lz2";
        fs::path p_enc_dec = temp_dir / "cli_enc_dec.txt";
        fs::path p_bad_dec = temp_dir / "cli_bad_dec.txt";
        write_all(p_in, orig);

        int code = 0;
        std::string ver = run_cli_capture(exe + " --version", code);
        check(code == 0 && ver.find("v2.0.0") != std::string::npos, "CLI --version");

        run_cli_capture(exe + " --compress \"" + p_in.string() + "\" \"" + p_plain.string() + "\"", code);
        check(code == 0, "CLI --compress (plano)");

        std::string insp_p = run_cli_capture(exe + " --inspect \"" + p_plain.string() + "\"", code);
        check(code == 0 && insp_p == "LZ2_PLAIN", "CLI --inspect detecta LZ2_PLAIN");

        run_cli_capture(exe + " --decompress \"" + p_plain.string() + "\" \"" + p_plain_dec.string() + "\"", code);
        check(code == 0 && read_all(p_plain_dec) == orig, "CLI --decompress plano sin contrasena");

        run_cli_capture(exe + " --encrypt \"" + p_in.string() + "\" \"" + p_enc.string() + "\" \"MiClave2026\"", code);
        check(code == 0, "CLI --encrypt (doble capa)");

        std::string insp_e = run_cli_capture(exe + " --inspect \"" + p_enc.string() + "\"", code);
        check(code == 0 && insp_e == "LZ2_ENCRYPTED", "CLI --inspect detecta LZ2_ENCRYPTED");

        run_cli_capture(exe + " --decompress \"" + p_enc.string() + "\" \"" + p_enc_dec.string() + "\" \"MiClave2026\"", code);
        check(code == 0 && read_all(p_enc_dec) == orig, "CLI --decompress cifrado con clave correcta");

        run_cli_capture(exe + " --decompress \"" + p_enc.string() + "\" \"" + p_bad_dec.string() + "\" \"ClaveIncorrecta\"", code);
        check(code == 2, "CLI --decompress cifrado con clave incorrecta retorna codigo 2");

        run_cli_capture(exe + " --decompress \"" + p_enc.string() + "\" \"" + p_bad_dec.string() + "\"", code);
        check(code == 2, "CLI --decompress cifrado sin contrasena retorna codigo 2");
    }

    fs::remove_all(temp_dir, ec);

    if (failures == 0) {
        std::cout << "\nTodas las pruebas pasaron correctamente.\n";
        return 0;
    } else {
        std::cerr << "\nPruebas fallidas: " << failures << "\n";
        return 1;
    }
}
