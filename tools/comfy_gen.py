"""Quick image generation with the local ComfyUI: type a prompt, get pictures.

Start it with comfy_gen.bat in the project root (double click), or:
  "D:\\AI Art\\ComfyUI_windows_portable\\python_embeded\\python.exe" -X utf8 tools\\comfy_gen.py

It starts ComfyUI itself if it is not running, asks for a prompt, a style, a format and how many
pictures, saves them to art_generated\\<date>\\ and opens the folder. Enter on an empty prompt
repeats the last one with new seeds; q quits. The pictures are raw concepts: game art is still
repainted into pixels afterwards (tools/ai_art.py --from ... --pixel N --colors K).
"""
import os
import re
import subprocess
import sys
import time
from datetime import datetime
from types import SimpleNamespace

sys.path.insert(0, os.path.dirname(__file__))
import ai_art  # noqa: E402

COMFY_DIR = r"D:\AI Art\ComfyUI_windows_portable"
OUT_ROOT = os.path.join(os.path.dirname(__file__), "..", "art_generated")

QUALITY = "masterpiece, best quality, "
NEGATIVE = ("text, watermark, signature, logo, blurry, lowres, worst quality, jpeg artifacts, 3d render, "
            "nsfw, nude, bad anatomy, extra fingers, cropped")

STYLES = {
    "1": ("Аніме-ілюстрація (чисто, найкраще для персонажів)", dict(prefix=QUALITY, lora_strength=0.0)),
    "2": ("Піксель-арт (LoRA pixel-art-xl, для фонів)", dict(prefix="pixel art, " + QUALITY, lora_strength=1.0)),
}
FORMATS = {
    "1": ("Персонаж на весь зріст (832x1216)", (832, 1216)),
    "2": ("Фон / пейзаж (1344x768)", (1344, 768)),
    "3": ("Квадрат (1024x1024)", (1024, 1024)),
}


def ask(question, options=None, default=None):
    if options:
        print(question)
        for key, (label, _) in options.items():
            print(f"  {key}) {label}" + ("   <- Enter" if key == default else ""))
    while True:
        answer = input("> " if options else question + " ").strip()
        if not answer and default is not None:
            return default
        if not options or answer in options:
            return answer
        print("Обери номер зі списку.")


def comfy_running():
    try:
        ai_art.call("/system_stats")
        return True
    except OSError:
        return False


def ensure_comfy():
    if comfy_running():
        return
    print("ComfyUI не запущено, запускаю... (перший раз до хвилини-двох)")
    subprocess.Popen(["cmd", "/c", "start", "", "Start ComfyUI.bat"], cwd=COMFY_DIR, shell=False)
    for _ in range(240):
        time.sleep(1)
        if comfy_running():
            print("ComfyUI готовий.")
            return
    sys.exit("ComfyUI так і не відповів. Запусти 'Start ComfyUI.bat' вручну й спробуй ще раз.")


def slug(text):
    s = re.sub(r"[^a-zA-Z0-9]+", "_", text.lower()).strip("_")
    return (s or "image")[:40]


def main():
    print("=== Генератор картинок ComfyUI (Pixel Realm) ===")
    print("Пиши промт АНГЛІЙСЬКОЮ: модель розуміє тільки її (теги через кому, напр. 1girl, solo, full body, ...).")
    print("Порожній промт = повторити попередній з новими сідами, q = вихід.\n")
    ensure_comfy()
    last = None
    while True:
        prompt = input("\nПромт: ").strip()
        if prompt.lower() in ("q", "й", "exit", "quit"):
            break
        if not prompt:
            if not last:
                continue
            prompt, style, fmt, count = last
            print(f"Повторюю: {prompt}")
        else:
            style = ask("Стиль:", STYLES, default="1")
            fmt = ask("Формат:", FORMATS, default="1")
            n = ask("Скільки картинок? (Enter = 2)", default="2")
            count = max(1, min(10, int(n) if n.isdigit() else 2))
        last = (prompt, style, fmt, count)

        w, h = FORMATS[fmt][1]
        args = SimpleNamespace(prompt=prompt, negative=NEGATIVE, w=w, h=h, steps=28, cfg=6.0,
                               checkpoint="Illustrious-XL-v0.1.safetensors", lora="pixel-art-xl.safetensors",
                               timeout=600, **STYLES[style][1])
        folder = os.path.abspath(os.path.join(OUT_ROOT, datetime.now().strftime("%Y-%m-%d")))
        os.makedirs(folder, exist_ok=True)
        stamp = datetime.now().strftime("%H%M%S")
        ensure_comfy()
        for i in range(count):
            seed = int.from_bytes(os.urandom(4), "little") & 0x7FFFFFFF
            print(f"  [{i + 1}/{count}] малюю (сід {seed})... ~1 хв")
            started = time.time()
            try:
                img = ai_art.generate(args, seed)
            except Exception as e:  # keep the session alive on a failed request
                print(f"  помилка: {e}")
                continue
            path = os.path.join(folder, f"{stamp}_{slug(prompt)}_{i + 1}_seed{seed}.png")
            img.save(path)
            print(f"  збережено за {time.time() - started:.0f} с: {path}")
        os.startfile(folder)
    print("Бувай!")


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\nЗупинено.")
