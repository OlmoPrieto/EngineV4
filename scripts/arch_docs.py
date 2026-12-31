#!/usr/bin/env python3
"""
Utilidad para modularizar y unificar la documentación de arquitectura de EngineV4.

Uso desde la raíz del repositorio:
  1) Trocear docs/ARCHITECTURE.md en docs/arch/*.md y generar el índice ligero:
       python3 scripts/arch_docs.py split

  2) Juntar las invariantes globales + todos los módulos en un único documento maestro:
       python3 scripts/arch_docs.py merge
     (Genera docs/FULL_ARCHITECTURE.md; añadir a .gitignore para que los agentes no lo lean)
"""

from __future__ import annotations

import argparse
import re
import shutil
import sys
from pathlib import Path
from typing import Dict, List, Tuple

INDEX_MARKER = "<!-- ARCH_INDEX_MARKER -->"

# Secciones globales breves que permanecen siempre en docs/ARCHITECTURE.md
GLOBAL_INVARIANT_KEYWORDS = (
    "Principios Core",
    "Render (Vulkan + Metal)",
)

# Definición ordenada de módulos por fase en docs/arch/
# (archivo, id_fase, titulo_fase, resumen_indice, palabras_clave_fallback)
PHASE_MODULES: List[Tuple[str, str, str, str, Tuple[str, ...]]] = [
    (
        "00_core_rhi.md",
        "F0",
        "Fase 0 — Cimientos DOD, Matemáticas, Contenedores y RHI Moderno",
        "`core::math`, `Handle<T>`, `CResourcePool`, `CEventQueue`, RHI 3D (Reverse-Z), Bindless y `CRenderGraph`.",
        (
            "Matemáticas",
            "Matematicas",
            "Contenedores Core",
            "RHI 3D",
            "Infraestructura Bindless",
            "Render Graph ligero",
        ),
    ),
    (
        "01_ecs_assets.md",
        "F1",
        "Fase 1 — Sparse Set ECS, Escena y Pipeline de Assets",
        "`CRegistry`, `CSparseSet`, `CCommandBuffer`, `Transform`, `CAssetManager`, mallas (OBJ/glTF/FBX), `.mat` y texturas Bindless.",
        (
            "Sparse Set ECS",
            "Jerarquía de Escena",
            "Jerarquia de Escena",
            "Pipeline de Assets",
        ),
    ),
    (
        "02_editor_viewport.md",
        "F2",
        "Fase 2 — Editor Dear ImGui y Viewport Offscreen",
        "Pase ImGui, `CViewport` offscreen redimensionable con borrado diferido, paneles, gizmos y serialización.",
        (
            "Viewport Offscreen",
            "Editor",
            "ImGui",
        ),
    ),
    (
        "03_pbr_shadows.md",
        "F3",
        "Fase 3 — Iluminación PBR y Sombras Direccionales",
        "Pase PBR Metallic-Roughness, luces en SSBO, Shadow Mapping Reverse-Z y barreras `DEPTH_ATTACHMENT -> SHADER_READ`.",
        (
            "Profundidad Direccional",
            "Barreras de Sombra",
            "Shadow",
            "PBR",
        ),
    ),
    (
        "04_physics.md",
        "F4",
        "Fase 4 — Físicas y Colisiones Custom (DOD)",
        "`CDynamicBVH`, Narrowphase, GJK, EPA, `CRigidBodyPool` SoA, `CContactSolver` PGS/NGS, raycasts y capsule sweeps.",
        (
            "Físicas y Colisiones",
            "Fisicas y Colisiones",
        ),
    ),
    (
        "05_jobs_skinning.md",
        "F5",
        "Fase 5 — Job System, Paralelismo Determinista y Skinning GPU",
        "`CJobSystem` lock-free, `CCommandBuffer` por worker, paralelización de transforms/BVH, `SkeletonAsset`, `AnimationClip` y GPU Skinning.",
        (
            "Sistema de Jobs",
            "Paralelismo Determinista",
            "Animación Esquelética",
            "Animacion Esqueletica",
            "Skinning en GPU",
        ),
    ),
    (
        "06_psy_particles.md",
        "F6",
        "Fase 6 — Sistema de Partículas PSY (`.psy`)",
        "`CChannelStore` SoA 64B, compactación dual, tick de 7 pasos, `.psy` + LUTs HDR + Hot-Reload, emisores, Bytecode VM y Vertex Pulling.",
        (
            "Partículas PSY",
            "Particulas PSY",
        ),
    ),
]

PHASE_TAG_TO_FILE: Dict[str, str] = {
    phase_id: filename for filename, phase_id, _title, _summary, _kw in PHASE_MODULES
}
PHASE_TAG_TO_FILE["F7"] = "07_destruction_nav.md"
PHASE_TAG_TO_FILE["F8"] = "08_cooker_pak.md"

UPCOMING_MODULES: List[Tuple[str, str]] = [
    ("07_destruction_nav.md", "Fase 7 — Terreno deformable 2.5D, Flow Fields y props pre-fracturados (pendiente)."),
    ("08_cooker_pak.md", "Fase 8 — Formato binario estándar, `engine_cooker`, `.pak` y preset `shipping` (pendiente)."),
]

PHASE_TAG_RE = re.compile(r"\b(F[0-8])-\d+")


def parse_h2_sections(markdown: str) -> Tuple[str, List[Tuple[str, str]]]:
    """Divide el markdown en cabecera inicial y lista de tuplas (titulo_h2, bloque_completo)."""
    matches = list(re.finditer(r"(?m)^##\s+(.+?)\s*$", markdown))
    if not matches:
        return markdown.strip(), []

    preamble = markdown[: matches[0].start()].strip()
    sections: List[Tuple[str, str]] = []
    for idx, match in enumerate(matches):
        start = match.start()
        end = matches[idx + 1].start() if idx + 1 < len(matches) else len(markdown)
        title = match.group(1).strip()
        body = markdown[start:end].strip()
        sections.append((title, body))
    return preamble, sections


def classify_section(title: str) -> str:
    """Devuelve 'GLOBAL' si es invariante global o el nombre de archivo destino en docs/arch/."""
    for kw in GLOBAL_INVARIANT_KEYWORDS:
        if kw in title:
            return "GLOBAL"

    # Prioridad 1: etiqueta explícita de fase en el título (p. ej. F5-02, F6-03a)
    m = PHASE_TAG_RE.search(title)
    if m:
        phase_id = m.group(1)
        if phase_id in PHASE_TAG_TO_FILE:
            return PHASE_TAG_TO_FILE[phase_id]

    # Prioridad 2: palabras clave para secciones sin etiqueta de fase (F0/F1 iniciales)
    for filename, _phase_id, _phase_title, _summary, keywords in PHASE_MODULES:
        for kw in keywords:
            if kw in title:
                return filename

    return "99_misc.md"


def build_index_markdown(
    global_blocks: List[str],
    written_files: Dict[str, List[str]],
) -> str:
    lines: List[str] = [
        "# Arquitectura del Motor 3D — Índice Maestro",
        INDEX_MARKER,
        "",
        "> **Regla para agentes IA (`@architect`, `@architect_deep`, `@cpp_dev`, `@qa_agent`):**",
        "> Este archivo es un **índice ligero**. NO vuelques especificaciones completas aquí.",
        "> Lee primero este índice y abre **únicamente los 1–2 archivos de `docs/arch/`** estrictamente relevantes para la tarea actual.",
        "> Documenta nuevas decisiones de diseño en el archivo correspondiente de `docs/arch/<fase>.md` (y añade una fila a la tabla solo si creas un módulo nuevo).",
        "",
    ]

    for block in global_blocks:
        lines.append(block.strip())
        lines.append("")

    lines.extend([
        "## Mapa de Módulos (`docs/arch/`)",
        "",
        "| Archivo | Fase / Dominio | Contenido principal | Secciones |",
        "| :--- | :--- | :--- | :---: |",
    ])

    for filename, _phase_id, phase_title, summary, _kw in PHASE_MODULES:
        if filename in written_files:
            count = len(written_files[filename])
            lines.append(f"| [`docs/arch/{filename}`](arch/{filename}) | {phase_title} | {summary} | {count} |")

    for filename, desc in UPCOMING_MODULES:
        if filename in written_files:
            count = len(written_files[filename])
            lines.append(f"| [`docs/arch/{filename}`](arch/{filename}) | {desc} | — | {count} |")

    if "99_misc.md" in written_files:
        count = len(written_files["99_misc.md"])
        lines.append(
            f"| [`docs/arch/99_misc.md`](arch/99_misc.md) | Otros / Sin clasificar | Secciones adicionales preservadas automáticamente | {count} |"
        )

    pending_upcoming = [(f, d) for f, d in UPCOMING_MODULES if f not in written_files]
    if pending_upcoming:
        lines.extend([
            "",
            "### Próximos módulos reservados",
        ])
        for filename, desc in pending_upcoming:
            lines.append(f"- `docs/arch/{filename}` — {desc}")

    lines.extend([
        "",
        "## Compilación del documento maestro",
        "Para unificar las invariantes globales y todos los módulos en `docs/FULL_ARCHITECTURE.md` (archivo ignorado en Git para no inflar el contexto de los agentes):",
        "```bash",
        "python3 scripts/arch_docs.py merge",
        "```",
        "",
    ])

    return "\n".join(lines)


def cmd_split(repo_root: Path, no_backup: bool, force: bool) -> int:
    arch_file = repo_root / "docs" / "ARCHITECTURE.md"
    arch_dir = repo_root / "docs" / "arch"

    if not arch_file.exists():
        print(f"Error: no se encontró {arch_file}", file=sys.stderr)
        return 1

    raw = arch_file.read_text(encoding="utf-8")
    if INDEX_MARKER in raw and not force:
        print(
            "Aviso: docs/ARCHITECTURE.md ya contiene el índice modular (ARCH_INDEX_MARKER).\n"
            "No se ha modificado nada para evitar sobrescribir los archivos en docs/arch/.\n"
            "Si de verdad quieres repetirlo, restaura primero el backup o usa --force."
        )
        return 0

    _preamble, sections = parse_h2_sections(raw)
    if not sections:
        print("Error: no se encontraron secciones '## ' en docs/ARCHITECTURE.md.", file=sys.stderr)
        return 1

    if not no_backup:
        backup_path = arch_file.with_suffix(".md.bak")
        shutil.copy2(arch_file, backup_path)
        print(f"Backup guardado en: {backup_path}")

    global_blocks: List[str] = []
    buckets: Dict[str, List[str]] = {}
    unclassified: List[str] = []

    for title, block in sections:
        dest = classify_section(title)
        if dest == "GLOBAL":
            global_blocks.append(block)
        else:
            buckets.setdefault(dest, []).append(block)
            if dest == "99_misc.md":
                unclassified.append(title)

    arch_dir.mkdir(parents=True, exist_ok=True)
    module_titles = {m[0]: m[2] for m in PHASE_MODULES}
    for filename, desc in UPCOMING_MODULES:
        module_titles[filename] = desc
    module_titles["99_misc.md"] = "Secciones Adicionales"

    for filename, blocks in sorted(buckets.items()):
        header = f"# {module_titles.get(filename, filename)}\n\n"
        content = header + "\n\n".join(blocks).strip() + "\n"
        out_path = arch_dir / filename
        out_path.write_text(content, encoding="utf-8")
        print(f"Escrito: {out_path.relative_to(repo_root)} ({len(blocks)} secciones, {len(content.splitlines())} líneas)")

    index_md = build_index_markdown(global_blocks, buckets)
    arch_file.write_text(index_md, encoding="utf-8")
    print(f"Actualizado índice ligero: {arch_file.relative_to(repo_root)} ({len(index_md.splitlines())} líneas)")

    if unclassified:
        print("\nAviso — secciones enviadas a docs/arch/99_misc.md (revísalas por si quieres moverlas):")
        for t in unclassified:
            print(f"  - {t}")

    return 0


def cmd_merge(repo_root: Path, output_rel: str) -> int:
    arch_file = repo_root / "docs" / "ARCHITECTURE.md"
    arch_dir = repo_root / "docs" / "arch"
    out_file = repo_root / output_rel

    if not arch_dir.exists():
        print(f"Error: no existe {arch_dir}. Ejecuta primero 'split'.", file=sys.stderr)
        return 1

    parts: List[str] = ["# Arquitectura Completa de EngineV4"]

    # Extraer solo las invariantes globales de docs/ARCHITECTURE.md (omitiendo la tabla índice)
    if arch_file.exists():
        _, index_sections = parse_h2_sections(arch_file.read_text(encoding="utf-8"))
        for title, block in index_sections:
            if any(kw in title for kw in GLOBAL_INVARIANT_KEYWORDS):
                parts.append(block.strip())

    module_files = sorted(arch_dir.glob("*.md"))
    if not module_files:
        print(f"Error: no hay archivos .md dentro de {arch_dir}", file=sys.stderr)
        return 1

    for mod_path in module_files:
        text = mod_path.read_text(encoding="utf-8").strip()
        if not text:
            continue
        parts.append("---\n\n" + text)

    merged = "\n\n".join(parts).strip() + "\n"
    out_file.parent.mkdir(parents=True, exist_ok=True)
    out_file.write_text(merged, encoding="utf-8")
    print(f"Documento maestro generado: {out_file.relative_to(repo_root)} ({len(module_files)} módulos, {len(merged.splitlines())} líneas)")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Divide docs/ARCHITECTURE.md en docs/arch/*.md o recompila docs/FULL_ARCHITECTURE.md."
    )
    parser.add_argument(
        "--root",
        type=Path,
        default=Path.cwd(),
        help="Raíz del repositorio (por defecto, el directorio actual).",
    )

    sub = parser.add_subparsers(dest="command", required=True)

    p_split = sub.add_parser("split", help="Trocea docs/ARCHITECTURE.md en docs/arch/*.md y crea el índice ligero.")
    p_split.add_argument("--no-backup", action="store_true", help="No crear docs/ARCHITECTURE.md.bak.")
    p_split.add_argument("--force", action="store_true", help="Forzar ejecución aunque ya exista ARCH_INDEX_MARKER.")

    p_merge = sub.add_parser("merge", help="Concatena invariantes + docs/arch/*.md en un único documento.")
    p_merge.add_argument(
        "-o",
        "--output",
        default="docs/FULL_ARCHITECTURE.md",
        help="Ruta de salida relativa a la raíz del repo (por defecto: docs/FULL_ARCHITECTURE.md).",
    )

    args = parser.parse_args()
    repo_root = args.root.resolve()

    if args.command == "split":
        return cmd_split(repo_root, no_backup=args.no_backup, force=args.force)
    if args.command == "merge":
        return cmd_merge(repo_root, output_rel=args.output)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
