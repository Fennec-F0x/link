from pathlib import Path
import re

# --- Настройки ---
BASE_DIR = Path(__file__).resolve().parent
INPUT_DIR = BASE_DIR / "input"       # Папка с исходными файлами
OUTPUT_DIR = BASE_DIR / "output"     # Папка для результата
TARGET_LINES = 800                   # Желаемый размер части
MAX_LINES = 900                      # Жесткий лимит строк в файле
MIN_SEARCH_LINE = 650                # Не искать место разреза раньше этой позиции
RECURSIVE = True                     # Искать ли файлы во вложенных папках

EXTENSIONS = {
    ".cs", ".h", ".hpp", ".c", ".cpp", ".cc",
    ".txt", ".md", ".json", ".xml", ".yaml", ".yml",
    ".py", ".js", ".ts", ".shader", ".hlsl", ".glsl",
}

# Пропускаем уже нарезанные файлы вида Name_1.cs, чтобы не резать их повторно
ALREADY_SPLIT_RE = re.compile(r"_\d+$")


def read_lines_safely(path: Path) -> list[str]:
    for enc in ("utf-8-sig", "utf-8", "cp1251", "latin-1"):
        try:
            with path.open("r", encoding=enc, newline="") as f:
                return f.readlines()
        except UnicodeDecodeError:
            continue
    raise UnicodeDecodeError("unknown", b"", 0, 1, f"Не удалось прочитать {path}")


def compute_safe_boundaries(lines: list[str]) -> list[bool]:
    """
    safe[i] == True, если можно безопасно разрезать СРАЗУ ПОСЛЕ строки i
    (то есть между lines[i] и lines[i + 1]).
    """
    n = len(lines)
    safe = [True] * n
    in_block_comment = False
    in_string = False
    string_char = ""

    for i, line in enumerate(lines):
        j = 0
        length = len(line)
        while j < length:
            ch = line[j]
            nxt = line[j + 1] if j + 1 < length else ""

            if in_block_comment:
                if ch == "*" and nxt == "/":
                    in_block_comment = False
                    j += 2
                    continue
                j += 1
                continue

            if in_string:
                if ch == "\\":
                    j += 2
                    continue
                if ch == string_char:
                    in_string = False
                j += 1
                continue

            if ch == "/" and nxt == "/":
                # Остаток строки — однострочный комментарий
                break
            if ch == "/" and nxt == "*":
                in_block_comment = True
                j += 2
                continue
            if ch in ('"', "'"):
                in_string = True
                string_char = ch
                j += 1
                continue

            j += 1

        # Нельзя резать, если мы всё ещё внутри /* ... */
        if in_block_comment:
            safe[i] = False
            continue

        # Нельзя отрывать однострочный комментарий // или /// от следующей строки
        stripped = line.strip()
        if stripped.startswith("//") and i + 1 < n and lines[i + 1].strip() != "":
            safe[i] = False

    return safe


def find_split_index(lines: list[str], safe: list[bool], start: int) -> int:
    remaining = len(lines) - start
    if remaining <= MAX_LINES:
        return len(lines)

    ideal = start + TARGET_LINES
    low = start + MIN_SEARCH_LINE
    high = min(start + MAX_LINES - 1, len(lines) - 2)

    # 1. Ближайшая пустая строка к TARGET_LINES вне комментариев
    best_idx = None
    best_dist = float("inf")
    for i in range(low, high + 1):
        if safe[i] and lines[i].strip() == "":
            dist = abs(i - ideal)
            if dist < best_dist:
                best_dist = dist
                best_idx = i

    if best_idx is not None:
        return best_idx + 1

    # 2. Закрывающая скобка } или }; вне комментариев
    for i in range(high, low - 1, -1):
        if safe[i] and lines[i].strip() in {"}", "};"}:
            return i + 1

    # 3. Любая безопасная граница вне комментариев (даже чуть раньше MIN_SEARCH_LINE)
    for i in range(high, start, -1):
        if safe[i]:
            return i + 1

    # 4. Крайний случай (если комментарий длиннее 900 строк)
    return start + MAX_LINES


def split_file(src: Path, input_root: Path, output_root: Path) -> None:
    if ALREADY_SPLIT_RE.search(src.stem):
        return

    lines = read_lines_safely(src)
    safe = compute_safe_boundaries(lines)
    rel_parent = src.relative_to(input_root).parent
    dest_dir = output_root / rel_parent
    dest_dir.mkdir(parents=True, exist_ok=True)

    if len(lines) <= MAX_LINES:
        out_path = dest_dir / f"{src.stem}_1{src.suffix}"
        out_path.write_text("".join(lines), encoding="utf-8", newline="")
        print(f"{src.name} -> {out_path.name} ({len(lines)} строк)")
        return

    start = 0
    part = 1
    while start < len(lines):
        end = find_split_index(lines, safe, start)
        chunk = lines[start:end]
        out_path = dest_dir / f"{src.stem}_{part}{src.suffix}"
        out_path.write_text("".join(chunk), encoding="utf-8", newline="")
        print(f"{src.name} -> {out_path.name} ({len(chunk)} строк)")
        start = end
        part += 1


def main() -> None:
    if not INPUT_DIR.exists():
        print(f"Папка не найдена: {INPUT_DIR}")
        return

    pattern = "**/*" if RECURSIVE else "*"
    files = [
        p for p in sorted(INPUT_DIR.glob(pattern))
        if p.is_file() and p.suffix.lower() in EXTENSIONS
    ]
    if not files:
        print(f"В папке {INPUT_DIR} не найдено подходящих файлов.")
        return

    for path in files:
        split_file(path, INPUT_DIR, OUTPUT_DIR)


if __name__ == "__main__":
    main()
