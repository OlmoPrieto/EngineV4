#!/usr/bin/env python3
"""Genera un índice modular de la API pública C++20:
- docs/API_INDEX.md (mapa ultra-ligero de 1 línea por header)
- docs/api/<modulo>.md (firmas públicas detalladas por módulo)
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

DEFAULT_ROOTS = ("src", "include", "engine")
HEADER_EXTS = {".h", ".hpp", ".hh"}
EXCLUDED_DIRS = {
    ".git",
    ".agent_logs",
    "build",
    "out",
    "cmake-build-debug",
    "cmake-build-release",
    "third_party",
    "thirdparty",
    "external",
    "extern",
    "vendor",
    "deps",
    "libs",
    "tests",
    "test",
    "generated",
    "raylib",
    "stb",
    "enet",
}

COMMENT_OR_STRING_RE = re.compile(
    r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
    re.MULTILINE,
)


def strip_comments(code: str) -> str:
    return COMMENT_OR_STRING_RE.sub(
        lambda m: " " if m.group(0).startswith(("//", "/*")) else m.group(0),
        code,
    )


def remove_preprocessor(code: str) -> str:
    code = re.sub(r"\\\r?\n", " ", code)
    return "\n".join(line for line in code.splitlines() if not line.lstrip().startswith("#"))


def find_matching_brace(text: str, open_idx: int) -> int:
    depth = 0
    for i in range(open_idx, len(text)):
        ch = text[i]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return i
    return -1


def normalize_ws(text: str) -> str:
    text = re.sub(r"\s+", " ", text).strip()
    text = re.sub(r"\s*,\s*", ", ", text)
    text = re.sub(r"\(\s+", "(", text)
    text = re.sub(r"\s+\)", ")", text)
    text = re.sub(r"\s+;", ";", text)
    text = re.sub(r"\)(?=[A-Za-z0-9_=:])", ") ", text)
    return text.strip()


def strip_ctor_init_list(sig: str) -> str:
    m = re.search(r"\)\s*(?:noexcept(?:\([^)]*\))?\s*)?:\s*", sig)
    if m and not re.search(r"\b(class|struct|enum)\b", sig[: m.start()]):
        return sig[: m.start() + 1].strip()
    return sig


def extract_symbol_name(decl: str) -> str:
    parts = re.findall(r"`([^`]+)`", decl)
    raw = parts[-1] if parts else decl
    m = re.search(
        r"\b(?:enum\s+class|enum\s+struct|enum|class|struct)\s+"
        r"(?:alignas\([^)]*\)\s*)?(?:[A-Z0-9_]+_API\s+)?([A-Za-z_][A-Za-z0-9_]*)",
        raw,
    )
    if m:
        return m.group(1)
    m = re.search(r"\busing\s+([A-Za-z_][A-Za-z0-9_]*)\s*=", raw)
    if m:
        return m.group(1)
    m = re.search(r"([A-Za-z_][A-Za-z0-9_]*)\s*\(", raw)
    if m:
        return m.group(1) + "()"
    return raw[:36]


def resolve_module_name(rel_posix: str) -> str:
    parts = rel_posix.split("/")[:-1]
    while parts and parts[0].lower() in ("src", "include", "engine"):
        parts = parts[1:]
    if not parts:
        return "root"
    safe = re.sub(r"[^a-zA-Z0-9_-]+", "_", parts[0]).strip("_").lower()
    return safe or "root"


def extract_public_members(body: str, default_public: bool, max_members: int) -> list[str]:
    entries: list[str] = []
    is_public = default_public
    i = 0
    n = len(body)
    stmt_start = 0

    while i < n:
        ch = body[i]
        if stmt_start == i and ch.isspace():
            i += 1
            stmt_start = i
            continue

        if ch == ":":
            prefix = body[stmt_start:i].strip()
            if prefix in ("public", "protected", "private"):
                is_public = prefix == "public"
                i += 1
                stmt_start = i
                continue

        if ch == "{":
            end = find_matching_brace(body, i)
            if end == -1:
                break
            header_part = normalize_ws(body[stmt_start:i])
            if is_public and header_part:
                if re.search(r"\b(struct|class|enum|union)\b", header_part) and "(" not in header_part:
                    entries.append(f"{header_part} {{ ... }};")
                elif "(" in header_part:
                    entries.append(f"{strip_ctor_init_list(header_part)};")
                elif not header_part.startswith(("static_assert", "friend ")):
                    entries.append(f"{header_part.rstrip('= ')};")
            i = end + 1
            while i < n and body[i] in " \t\r\n;":
                i += 1
            stmt_start = i
            continue

        if ch == ";":
            stmt = normalize_ws(body[stmt_start:i])
            if is_public and stmt and not stmt.startswith(("friend ", "static_assert")):
                entries.append(f"{stmt};")
            i += 1
            stmt_start = i
            continue

        i += 1

    if len(entries) > max_members:
        extra = len(entries) - max_members
        entries = entries[:max_members] + [f"// ... (+{extra} miembros públicos más)"]
    return entries


def parse_scope(code: str, ns_prefix: str, max_members: int) -> list[tuple[str, list[str]]]:
    items: list[tuple[str, list[str]]] = []
    i = 0
    n = len(code)
    stmt_start = 0

    while i < n:
        ch = code[i]
        if stmt_start == i and ch.isspace():
            i += 1
            stmt_start = i
            continue

        if ch == "{":
            end = find_matching_brace(code, i)
            if end == -1:
                break
            header = normalize_ws(code[stmt_start:i])
            inner = code[i + 1 : end]
            prefix_tag = f"`{ns_prefix}` " if ns_prefix else ""

            ns_match = re.fullmatch(r"(?:inline\s+)?namespace(?:\s+([A-Za-z0-9_:]+))?", header)
            if ns_match:
                ns_name = ns_match.group(1) or "(anon)"
                new_prefix = f"{ns_prefix}::{ns_name}" if ns_prefix else ns_name
                items.extend(parse_scope(inner, new_prefix, max_members))
            elif header.startswith('extern "C"'):
                items.extend(parse_scope(inner, ns_prefix, max_members))
            elif re.search(r"\benum\b", header):
                raw_vals = [normalize_ws(v).split("=")[0].strip() for v in inner.split(",") if v.strip()]
                if len(raw_vals) > 10:
                    vals_str = ", ".join(raw_vals[:10]) + f", ... (+{len(raw_vals) - 10})"
                else:
                    vals_str = ", ".join(raw_vals)
                items.append((f"{prefix_tag}`{header}`", [vals_str] if vals_str else []))
            elif re.search(r"\b(class|struct)\b", header):
                m_type = re.search(r"\b(class|struct)\b", header)
                assert m_type is not None
                after_kw = re.sub(r"alignas\s*\([^)]*\)", "", header[m_type.end() :])
                if "(" in after_kw:
                    items.append((f"{prefix_tag}`{header};`", []))
                else:
                    is_struct = m_type.group(1) == "struct"
                    members = extract_public_members(inner, default_public=is_struct, max_members=max_members)
                    items.append((f"{prefix_tag}`{header}`", members))
            elif "(" in header:
                items.append((f"{prefix_tag}`{header};`", []))

            i = end + 1
            while i < n and code[i] in " \t\r\n;":
                i += 1
            stmt_start = i
            continue

        if ch == ";":
            stmt = normalize_ws(code[stmt_start:i])
            if stmt:
                is_fwd = bool(
                    re.fullmatch(
                        r"(?:template\s*<[^>]*>\s*)?(?:class|struct|enum(?:\s+class)?)\s+"
                        r"[A-Za-z0-9_]+(?:\s*:\s*[A-Za-z0-9_:]+)?",
                        stmt,
                    )
                )
                if not is_fwd and not stmt.startswith(("static_assert", "using namespace")):
                    if stmt.startswith("using ") or "(" in stmt or "constexpr " in stmt:
                        prefix_tag = f"`{ns_prefix}` " if ns_prefix else ""
                        items.append((f"{prefix_tag}`{stmt};`", []))
            i += 1
            stmt_start = i
            continue

        i += 1

    return items


def collect_headers(repo_root: Path, roots: list[str]) -> list[Path]:
    found: list[Path] = []
    for rel in roots:
        base = repo_root / rel
        if not base.exists():
            continue
        for path in base.rglob("*"):
            if path.suffix.lower() not in HEADER_EXTS or not path.is_file():
                continue
            rel_parts = set(path.relative_to(repo_root).parts[:-1])
            if rel_parts & EXCLUDED_DIRS:
                continue
            found.append(path)
    return sorted(set(found), key=lambda p: p.as_posix().lower())


def write_utf8_lf(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def build_outputs(
    repo_root: Path, headers: list[Path], max_members: int
) -> tuple[str, dict[str, str], dict[str, tuple[int, int]]]:
    grouped: dict[str, list[tuple[str, list[tuple[str, list[str]]]]]] = {}
    indexed_headers = 0

    for hpath in headers:
        try:
            raw = hpath.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue
        cleaned = remove_preprocessor(strip_comments(raw))
        symbols = parse_scope(cleaned, "", max_members)
        if not symbols:
            continue
        rel = hpath.relative_to(repo_root).as_posix()
        module = resolve_module_name(rel)
        grouped.setdefault(module, []).append((rel, symbols))
        indexed_headers += 1

    index_lines: list[str] = [
        "# EngineV4 — API Index (Auto-generado)",
        "",
        "> **NO editar a mano.** Regenerar con `python scripts/generate_api_index.py`.",
        "> **Uso obligatorio para agentes:** lee este índice primero y abre **SOLO los 1–2 archivos `docs/api/<modulo>.md`** estrictamente relevantes para tu tarea.",
        f"> Headers indexados: **{indexed_headers}** en **{len(grouped)}** módulos.",
        "",
    ]

    module_files: dict[str, str] = {}
    stats: dict[str, tuple[int, int]] = {}

    for module in sorted(grouped):
        entries = grouped[module]
        mod_rel = f"docs/api/{module}.md"
        index_lines.append(f"## `{module}` — ver `{mod_rel}` ({len(entries)} headers)")

        mod_lines: list[str] = [
            f"# API del módulo `{module}` (Auto-generado)",
            "",
            "> **NO editar a mano.** Regenerar con `python scripts/generate_api_index.py`.",
            "",
        ]

        for rel, symbols in entries:
            seen_names: list[str] = []
            for decl, _ in symbols:
                name = extract_symbol_name(decl)
                if name not in seen_names:
                    seen_names.append(name)
            preview = ", ".join(seen_names[:10])
            if len(seen_names) > 10:
                preview += f", ... (+{len(seen_names) - 10})"
            index_lines.append(f"- `{rel}` — {preview}")

            mod_lines.append(f"## `{rel}`")
            for decl, members in symbols:
                mod_lines.append(f"- {decl}")
                for member in members:
                    mod_lines.append(f"  - `{member}`")
            mod_lines.append("")

        index_lines.append("")
        mod_text = "\n".join(mod_lines).rstrip() + "\n"
        module_files[module] = mod_text
        stats[module] = (len(entries), mod_text.count("\n"))

    index_text = "\n".join(index_lines).rstrip() + "\n"
    return index_text, module_files, stats


def main() -> int:
    parser = argparse.ArgumentParser(description="Genera docs/API_INDEX.md y docs/api/<modulo>.md.")
    parser.add_argument("--roots", nargs="+", default=list(DEFAULT_ROOTS), help="Carpetas raíz a escanear.")
    parser.add_argument("--output", default="docs/API_INDEX.md", help="Archivo índice maestro.")
    parser.add_argument("--modules-dir", default="docs/api", help="Carpeta de fichas por módulo.")
    parser.add_argument("--max-members", type=int, default=24, help="Máximo de miembros por clase/struct.")
    parser.add_argument("--check", action="store_true", help="Devuelve exit code 1 si algún archivo está desactualizado.")
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parent.parent
    out_path = repo_root / args.output
    modules_dir = repo_root / args.modules_dir

    headers = collect_headers(repo_root, args.roots)
    index_text, module_files, stats = build_outputs(repo_root, headers, args.max_members)

    if args.check:
        stale = False
        current_idx = out_path.read_text(encoding="utf-8") if out_path.exists() else ""
        if current_idx != index_text:
            stale = True
        existing_mods = {p.stem for p in modules_dir.glob("*.md")} if modules_dir.exists() else set()
        if existing_mods != set(module_files.keys()):
            stale = True
        else:
            for mod, expected in module_files.items():
                mod_path = modules_dir / f"{mod}.md"
                if not mod_path.exists() or mod_path.read_text(encoding="utf-8") != expected:
                    stale = True
                    break
        if stale:
            print("[STALE] El índice API está desactualizado. Ejecuta: python scripts/generate_api_index.py")
            return 1
        print(f"[OK] Índice API al día ({len(headers)} headers, {index_text.count(chr(10))} líneas en índice maestro).")
        return 0

    write_utf8_lf(out_path, index_text)
    modules_dir.mkdir(parents=True, exist_ok=True)
    for old_file in modules_dir.glob("*.md"):
        if old_file.stem not in module_files:
            old_file.unlink()
    for mod, text in module_files.items():
        write_utf8_lf(modules_dir / f"{mod}.md", text)

    print(
        f"[OK] Generado {args.output} ({len(headers)} headers -> {index_text.count(chr(10))} líneas) "
        f"+ {len(module_files)} módulos en {args.modules_dir}/:"
    )
    for mod in sorted(stats):
        h_cnt, l_cnt = stats[mod]
        print(f"  - {mod:18s}: {h_cnt:3d} headers, {l_cnt:4d} líneas")
    return 0


if __name__ == "__main__":
    sys.exit(main())