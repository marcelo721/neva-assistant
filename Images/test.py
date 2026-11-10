from pathlib import Path

# Pasta onde estão os .bin
INPUT_DIR = Path("frames")

# Pasta onde os .h serão gerados
OUTPUT_DIR = Path("frames_h")

WIDTH = 240
HEIGHT = 320
EXPECTED_SIZE = WIDTH * HEIGHT * 2


def convert_bin_to_h(bin_path, h_path, frame_number):
    data = bin_path.read_bytes()

    if len(data) != EXPECTED_SIZE:
        raise ValueError(
            f"{bin_path.name}: tamanho incorreto. "
            f"Esperado {EXPECTED_SIZE}, recebido {len(data)}"
        )

    pixels = []

    # Cada pixel RGB565 = 2 bytes
    for i in range(0, len(data), 2):
        high = data[i]
        low = data[i + 1]

        # RGB565 em big-endian
        pixel = (high << 8) | low

        pixels.append(pixel)

    array_name = f"frame_{frame_number:03d}"

    with h_path.open("w", encoding="utf-8") as f:

        f.write("#pragma once\n\n")
        f.write("#include <Arduino.h>\n\n")

        f.write(
            f"const uint16_t {array_name}[{WIDTH * HEIGHT}] PROGMEM = {{\n"
        )

        for i in range(0, len(pixels), 12):
            line = pixels[i:i + 12]

            values = ", ".join(
                f"0x{pixel:04X}" for pixel in line
            )

            f.write(f"    {values},\n")

        f.write("};\n")

    print(f"[OK] {bin_path.name} -> {h_path.name}")


def main():
    OUTPUT_DIR.mkdir(exist_ok=True)

    for frame_number in range(1, 19):

        bin_path = INPUT_DIR / f"frame_{frame_number:03d}.bin"
        h_path = OUTPUT_DIR / f"frame_{frame_number:03d}.h"

        if not bin_path.exists():
            print(f"[ERRO] Arquivo não encontrado: {bin_path}")
            continue

        convert_bin_to_h(
            bin_path,
            h_path,
            frame_number
        )

    print("\nConversão concluída!")


if __name__ == "__main__":
    main()