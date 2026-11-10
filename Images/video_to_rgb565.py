import os
import subprocess
import argparse
from PIL import Image


def rgb888_to_rgb565(image):
    """
    Converte uma imagem RGB888 para RGB565.
    Retorna os bytes no formato RGB565 big-endian.
    """

    image = image.convert("RGB")

    width, height = image.size
    pixels = image.load()

    data = bytearray()

    for y in range(height):
        for x in range(width):
            r, g, b = pixels[x, y]

            # RGB888 -> RGB565
            rgb565 = (
                ((r >> 3) << 11)
                | ((g >> 2) << 5)
                | (b >> 3)
            )

            # Big-endian: byte alto primeiro
            data.append((rgb565 >> 8) & 0xFF)
            data.append(rgb565 & 0xFF)

    return bytes(data)


def extract_frames(video, temp_dir, fps, width, height):
    """
    Usa FFmpeg para extrair os frames do vídeo.
    """

    os.makedirs(temp_dir, exist_ok=True)

    output_pattern = os.path.join(
        temp_dir,
        "frame_%03d.png"
    )

    command = [
        "ffmpeg",
        "-y",
        "-i",
        video,
        "-vf",
        f"fps={fps},scale={width}:{height}:flags=lanczos",
        output_pattern
    ]

    print("\nExecutando FFmpeg...")
    print(" ".join(command))
    print()

    result = subprocess.run(command)

    if result.returncode != 0:
        raise RuntimeError(
            "FFmpeg terminou com erro."
        )


def convert_frames(temp_dir, output_dir, width, height):
    """
    Converte todos os PNGs para RGB565.
    """

    os.makedirs(output_dir, exist_ok=True)

    frames = sorted(
        file
        for file in os.listdir(temp_dir)
        if file.lower().endswith(".png")
    )

    if not frames:
        raise RuntimeError(
            "Nenhum frame PNG encontrado."
        )

    print(f"\nEncontrados {len(frames)} frames.\n")

    expected_size = width * height * 2

    for index, filename in enumerate(frames, start=1):

        input_path = os.path.join(
            temp_dir,
            filename
        )

        output_filename = f"frame_{index:03d}.bin"

        output_path = os.path.join(
            output_dir,
            output_filename
        )

        print(
            f"[{index:03d}/{len(frames):03d}] "
            f"{filename} -> {output_filename}"
        )

        image = Image.open(input_path)

        if image.size != (width, height):
            image = image.resize(
                (width, height),
                Image.Resampling.LANCZOS
            )

        rgb565_data = rgb888_to_rgb565(image)

        with open(output_path, "wb") as file:
            file.write(rgb565_data)

        actual_size = os.path.getsize(output_path)

        if actual_size != expected_size:
            raise RuntimeError(
                f"Tamanho incorreto em {output_filename}: "
                f"{actual_size} bytes. "
                f"Esperado: {expected_size} bytes."
            )

    print("\nConversão concluída!")
    print(f"Frames: {len(frames)}")
    print(f"Resolução: {width}x{height}")
    print(f"Tamanho por frame: {expected_size} bytes")
    print(f"Pasta de saída: {output_dir}")


def main():

    parser = argparse.ArgumentParser(
        description=(
            "Converte um vídeo MP4 em frames RGB565 "
            "para uso em displays como o ST7789."
        )
    )

    parser.add_argument(
        "video",
        help="Arquivo de vídeo, por exemplo neva.mp4"
    )

    parser.add_argument(
        "--fps",
        type=float,
        default=8,
        help="FPS da animação. Padrão: 8"
    )

    parser.add_argument(
        "--width",
        type=int,
        default=240,
        help="Largura. Padrão: 240"
    )

    parser.add_argument(
        "--height",
        type=int,
        default=320,
        help="Altura. Padrão: 320"
    )

    parser.add_argument(
        "--output",
        default="frames_rgb565",
        help="Pasta de saída"
    )

    parser.add_argument(
        "--keep-png",
        action="store_true",
        help="Mantém os PNGs temporários"
    )

    args = parser.parse_args()

    video = args.video

    if not os.path.isfile(video):
        raise FileNotFoundError(
            f"Vídeo não encontrado: {video}"
        )

    temp_dir = "_temp_frames"

    print("=" * 60)
    print("VIDEO -> RGB565")
    print("=" * 60)

    print(f"Vídeo      : {video}")
    print(f"FPS        : {args.fps}")
    print(f"Resolução  : {args.width}x{args.height}")
    print(f"Saída      : {args.output}")

    try:

        # 1. Extrair frames com FFmpeg
        extract_frames(
            video,
            temp_dir,
            args.fps,
            args.width,
            args.height
        )

        # 2. Converter PNG -> RGB565
        convert_frames(
            temp_dir,
            args.output,
            args.width,
            args.height
        )

    finally:

        # Remove PNGs temporários
        if not args.keep_png and os.path.exists(temp_dir):

            print("\nRemovendo frames temporários...")

            for file in os.listdir(temp_dir):

                path = os.path.join(
                    temp_dir,
                    file
                )

                try:
                    os.remove(path)
                except Exception:
                    pass

            try:
                os.rmdir(temp_dir)
            except Exception:
                pass

    print("\n" + "=" * 60)
    print("FINALIZADO")
    print("=" * 60)


if __name__ == "__main__":
    main()