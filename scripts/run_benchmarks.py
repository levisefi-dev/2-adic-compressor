import os
import sys
import math
import time
import zlib
import bz2
import lzma
import json
import random
import tempfile
import subprocess
from collections import Counter

PROJECT_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENGINE_EXE = os.path.join(PROJECT_ROOT, "build", "archivero.exe")


def shannon_entropy(data: bytes) -> float:
    if not data:
        return 0.0
    n = len(data)
    counts = Counter(data)
    return -sum((c / n) * math.log2(c / n) for c in counts.values())


def chi_square_bytes(data: bytes) -> tuple[float, float]:
    """Calcula chi-cuadrado (df=255) para distribución uniforme de bytes y z-score aproximado."""
    if not data:
        return 0.0, 0.0
    n = len(data)
    expected = n / 256.0
    counts = [0] * 256
    for b in data:
        counts[b] += 1
    chi2 = sum(((c - expected) ** 2) / expected for c in counts)
    # Aproximación Wilson-Hilferty para df=255 (media=255, desv=sqrt(510))
    z = (chi2 - 255.0) / math.sqrt(510.0)
    return chi2, z


def avalanche_bit_diff(a: bytes, b: bytes) -> tuple[float, int, int]:
    """Porcentaje de bits distintos entre el prefijo común de dos buffers."""
    n = min(len(a), len(b))
    if n == 0:
        return 0.0, 0, 0
    diff_bits = 0
    for x, y in zip(a[:n], b[:n]):
        diff_bits += (x ^ y).bit_count()
    total_bits = n * 8
    return (diff_bits / total_bits) * 100.0, diff_bits, total_bits


def build_datasets() -> list[tuple[str, bytes]]:
    datasets: list[tuple[str, bytes]] = []

    # 1. Código fuente y LaTeX real del proyecto
    src_parts = []
    for rel in [
        "docs/documentation.tex",
        "src/compressor_2adic.cpp",
        "src/abc_cipher.cpp",
        "src/main.cpp",
        "gui/app.py",
    ]:
        full = os.path.join(PROJECT_ROOT, rel)
        if os.path.isfile(full):
            with open(full, "rb") as f:
                src_parts.append(f.read())
    datasets.append(("Código + LaTeX (proyecto real)", b"\n".join(src_parts)))

    # 2. Logs / JSON repetitivo estructurado (~256 KB)
    lines = []
    rng = random.Random(2026)
    levels = ["INFO", "INFO", "INFO", "WARN", "DEBUG"]
    services = ["compressor", "abc_cipher", "bit_writer", "lz77_dict", "gui_worker"]
    i = 0
    while sum(len(x) for x in lines) < 262144:
        entry = {
            "ts": f"2026-12-28T13:{(i // 60) % 60:02d}:{i % 60:02d}Z",
            "level": levels[i % len(levels)],
            "service": services[i % len(services)],
            "block_id": i % 16,
            "status": "OK",
            "bytes": 32768 if i % 3 else 16384,
            "msg": "Bloque procesado correctamente en la vecindad ultrametrica Z_2",
        }
        lines.append(json.dumps(entry, ensure_ascii=False) + "\n")
        i += 1
    datasets.append(("Logs JSON estructurados (~256 KB)", "".join(lines).encode("utf-8")[:262144]))

    # 3. Binario heterogéneo multi-bloque (256 KB: patrones + ruido determinista)
    buf = bytearray()
    state = 0x13579BDF
    while len(buf) < 262144:
        chunk_idx = len(buf) // 256
        if chunk_idx % 2 == 0:
            for k in range(256):
                buf.append((k % 16) * 17)
        else:
            for _ in range(256):
                state = (state * 1664525 + 1013904223) & 0xFFFFFFFF
                buf.append((state >> 24) & 0xFF)
    datasets.append(("Binario heterogéneo (256 KB)", bytes(buf[:262144])))

    # 4. Documento PDF real del repositorio
    pdf_path = os.path.join(PROJECT_ROOT, "docs", "documentation.pdf")
    if os.path.isfile(pdf_path):
        with open(pdf_path, "rb") as f:
            datasets.append(("PDF real (documentation.pdf)", f.read()))

    # 5. Datos de alta entropía / pseudoaleatorios (128 KB, peor caso)
    rand_bytes = bytes(rng.getrandbits(8) for _ in range(131072))
    datasets.append(("Alta entropía / ruido (128 KB)", rand_bytes))

    return datasets


def run_archivero(args: list[str]) -> float:
    t0 = time.perf_counter()
    res = subprocess.run([ENGINE_EXE] + args, capture_output=True, text=True)
    dt = time.perf_counter() - t0
    if res.returncode != 0:
        raise RuntimeError(f"archivero failed ({res.returncode}): {res.stderr or res.stdout}")
    return max(dt, 1e-9)


def main():
    if not os.path.isfile(ENGINE_EXE):
        print(f"ERROR: No se encontro {ENGINE_EXE}", file=sys.stderr)
        sys.exit(1)

    datasets = build_datasets()
    print("=== BENCHMARKS DE COMPRESION ===")
    print(f"Motor: {ENGINE_EXE}")

    with tempfile.TemporaryDirectory(prefix="arch2a_bench_") as tmp:
        results = []
        for name, data in datasets:
            orig_size = len(data)
            in_path = os.path.join(tmp, "in.bin")
            plain_lz2 = os.path.join(tmp, "plain.lz2")
            plain_dec = os.path.join(tmp, "plain.dec")
            enc_lz2 = os.path.join(tmp, "enc.lz2")
            enc_dec = os.path.join(tmp, "enc.dec")

            with open(in_path, "wb") as f:
                f.write(data)

            # Archivero 2-Ádico plano
            t_c_plain = run_archivero(["--compress", in_path, plain_lz2])
            t_d_plain = run_archivero(["--decompress", plain_lz2, plain_dec])
            plain_size = os.path.getsize(plain_lz2)
            assert open(plain_dec, "rb").read() == data, f"Mismatch plano en {name}"

            # Archivero 2-Ádico cifrado (doble capa)
            pw = "ClaveBenchmark2026"
            t_c_enc = run_archivero(["--encrypt", in_path, enc_lz2, pw])
            t_d_enc = run_archivero(["--decompress", enc_lz2, enc_dec, pw])
            enc_size = os.path.getsize(enc_lz2)
            assert open(enc_dec, "rb").read() == data, f"Mismatch cifrado en {name}"

            # zlib (DEFLATE nivel 6)
            t0 = time.perf_counter()
            z_data = zlib.compress(data, level=6)
            t_c_zlib = max(time.perf_counter() - t0, 1e-9)
            t0 = time.perf_counter()
            assert zlib.decompress(z_data) == data
            t_d_zlib = max(time.perf_counter() - t0, 1e-9)

            # bz2 (nivel 9)
            t0 = time.perf_counter()
            b_data = bz2.compress(data, compresslevel=9)
            t_c_bz2 = max(time.perf_counter() - t0, 1e-9)
            t0 = time.perf_counter()
            assert bz2.decompress(b_data) == data
            t_d_bz2 = max(time.perf_counter() - t0, 1e-9)

            # lzma (preset 6)
            t0 = time.perf_counter()
            l_data = lzma.compress(data, preset=6)
            t_c_lzma = max(time.perf_counter() - t0, 1e-9)
            t0 = time.perf_counter()
            assert lzma.decompress(l_data) == data
            t_d_lzma = max(time.perf_counter() - t0, 1e-9)

            row = {
                "name": name,
                "orig": orig_size,
                "plain_size": plain_size,
                "plain_save": (1.0 - plain_size / orig_size) * 100.0,
                "plain_cmbs": (orig_size / (1024 * 1024)) / t_c_plain,
                "plain_dmbs": (orig_size / (1024 * 1024)) / t_d_plain,
                "enc_size": enc_size,
                "enc_save": (1.0 - enc_size / orig_size) * 100.0,
                "enc_cmbs": (orig_size / (1024 * 1024)) / t_c_enc,
                "enc_dmbs": (orig_size / (1024 * 1024)) / t_d_enc,
                "zlib_size": len(z_data),
                "zlib_save": (1.0 - len(z_data) / orig_size) * 100.0,
                "zlib_cmbs": (orig_size / (1024 * 1024)) / t_c_zlib,
                "zlib_dmbs": (orig_size / (1024 * 1024)) / t_d_zlib,
                "bz2_size": len(b_data),
                "bz2_save": (1.0 - len(b_data) / orig_size) * 100.0,
                "bz2_cmbs": (orig_size / (1024 * 1024)) / t_c_bz2,
                "bz2_dmbs": (orig_size / (1024 * 1024)) / t_d_bz2,
                "lzma_size": len(l_data),
                "lzma_save": (1.0 - len(l_data) / orig_size) * 100.0,
                "lzma_cmbs": (orig_size / (1024 * 1024)) / t_c_lzma,
                "lzma_dmbs": (orig_size / (1024 * 1024)) / t_d_lzma,
            }
            results.append(row)

            print(
                f"- {name}: orig={orig_size} B | "
                f"2a_plain={plain_size} B ({row['plain_save']:+.1f}%, {row['plain_cmbs']:.2f}/{row['plain_dmbs']:.2f} MB/s) | "
                f"2a_enc={enc_size} B ({row['enc_save']:+.1f}%, {row['enc_cmbs']:.2f}/{row['enc_dmbs']:.2f} MB/s) | "
                f"zlib={len(z_data)} B ({row['zlib_save']:+.1f}%) | "
                f"bz2={len(b_data)} B ({row['bz2_save']:+.1f}%) | "
                f"lzma={len(l_data)} B ({row['lzma_save']:+.1f}%)"
            )

        # === Pruebas criptográficas sobre el archivo cifrado (.lz2 v2 sin los 8 B de cabecera) ===
        print("\n=== METRICAS CRIPTOGRAFICAS (ENTROPIA, CHI2, AVALANCHA) ===")
        sample_name, sample_data = datasets[0]
        in_path = os.path.join(tmp, "crypto_in.bin")
        enc1_path = os.path.join(tmp, "enc1.lz2")
        enc2_path = os.path.join(tmp, "enc2.lz2")
        plain_path = os.path.join(tmp, "plain.lz2")
        with open(in_path, "wb") as f:
            f.write(sample_data)

        run_archivero(["--compress", in_path, plain_path])
        run_archivero(["--encrypt", in_path, enc1_path, "ClavePrueba2026"])
        run_archivero(["--encrypt", in_path, enc2_path, "ClavePrueba2027"])

        plain_body = open(plain_path, "rb").read()[8:]
        enc1_body = open(enc1_path, "rb").read()[8:]
        enc2_body = open(enc2_path, "rb").read()[8:]

        h_orig = shannon_entropy(sample_data)
        h_plain = shannon_entropy(plain_body)
        h_enc = shannon_entropy(enc1_body)
        chi2_enc, z_enc = chi_square_bytes(enc1_body)
        aval_pct, diff_bits, total_bits = avalanche_bit_diff(enc1_body, enc2_body)

        print(f"Muestra: {sample_name} ({len(sample_data)} B)")
        print(f"Entropia original:           {h_orig:.4f} bits/byte")
        print(f"Entropia solo comprimido:    {h_plain:.4f} bits/byte")
        print(f"Entropia comprimido+cifrado: {h_enc:.4f} bits/byte (ideal: 8.0000)")
        print(f"Chi-cuadrado criptograma:    {chi2_enc:.2f} (df=255, z={z_enc:+.2f})")
        print(f"Avalancha (1 char clave):    {aval_pct:.2f}% ({diff_bits}/{total_bits} bits distintos, ideal: ~50.00%)")

        # Prueba con contraseña modificada y un byte distinto en entrada (logs repetitivos)
        logs_name, logs_data = datasets[1]
        l_in1 = os.path.join(tmp, "l1.bin")
        l_in2 = os.path.join(tmp, "l2.bin")
        l_e1 = os.path.join(tmp, "l1.lz2")
        l_e2 = os.path.join(tmp, "l2.lz2")
        with open(l_in1, "wb") as f:
            f.write(logs_data)
        logs_data2 = bytes([logs_data[0] ^ 1]) + logs_data[1:]
        with open(l_in2, "wb") as f:
            f.write(logs_data2)
        run_archivero(["--encrypt", l_in1, l_e1, "ClavePrueba2026"])
        run_archivero(["--encrypt", l_in2, l_e2, "ClavePrueba2026"])
        le1_body = open(l_e1, "rb").read()[8:]
        le2_body = open(l_e2, "rb").read()[8:]
        h_le = shannon_entropy(le1_body)
        chi2_le, z_le = chi_square_bytes(le1_body)
        print(f"\nMuestra logs ({len(logs_data)} B): entropia_cifrada={h_le:.4f} bits/byte, chi2={chi2_le:.2f} (z={z_le:+.2f})")
        print(f"Entropia original logs:      {shannon_entropy(logs_data):.4f} bits/byte")
        print(f"Difusion 1-bit plaintext (nota stream cipher): {avalanche_bit_diff(le1_body, le2_body)[0]:.4f}%")

        # Imprimir JSON compacto al final si se solicita --json
        if "--json" in sys.argv:
            print("\n=== JSON ===")
            print(json.dumps(results, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()
