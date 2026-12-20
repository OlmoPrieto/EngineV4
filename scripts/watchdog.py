import re
import shutil
import subprocess
import sys
import time
from datetime import datetime
from pathlib import Path

PLAN_FILE = Path("docs/PLAN.md")
PROMPT = (
    "Lee docs/STATE.md y docs/PLAN.md. "
    "Ejecuta SOLO la tarea marcada como 'Siguiente tarea'. "
    "Usa el agente @architect si faltan headers, @cpp_dev para implementar "
    "y @qa_agent para verificar, actualizar STATE.md y hacer commit. "
    "No avances a la siguiente tarea."
)

CLI_BIN = shutil.which("agy") or r"C:\Users\olmop\AppData\Local\agy\bin\agy.exe"
CLI_CMD = [CLI_BIN, "--remote-control","--model", "gemini-4-carbon", "-p", PROMPT]


def now() -> str:
    return datetime.now().strftime("%H:%M:%S")


def has_pending_tasks() -> bool:
    if not PLAN_FILE.exists():
        print(f"[WATCHDOG {now()}] No se encontró {PLAN_FILE}. Saliendo.", flush=True)
        return False
    text = PLAN_FILE.read_text(encoding="utf-8")
    return "- [ ]" in text


def reset_dirty_worktree():
    """Si la sesión murió a medias por cuota, limpia cambios sin commitear."""
    subprocess.run(["git", "checkout", "--", "."], check=False)
    subprocess.run(["git", "clean", "-fd"], check=False)


def run_agy():
    """Ejecuta agy.exe, muestra su salida al terminar y devuelve (codigo, texto)."""
    collected = []
    proc = subprocess.Popen(
        CLI_CMD,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        stdin=subprocess.DEVNULL,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    for line in proc.stdout:
        print(line, end="", flush=True)
        collected.append(line)
    proc.wait()
    return proc.returncode, "".join(collected)


def run_loop():
    print(f"[WATCHDOG {now()}] Iniciando con binario: {CLI_BIN}", flush=True)

    while has_pending_tasks():
        print(
            f"\n[WATCHDOG {now()}] Lanzando nueva sesión limpia para la siguiente tarea... "
            "(agy -p suele imprimir todo al finalizar la tarea)",
            flush=True,
        )
        returncode, output = run_agy()

        # Detección de límite semanal
        if re.search(r"weekly.*(limit|quota)|reset in \d+ days", output, re.IGNORECASE):
            print(
                f"[WATCHDOG {now()}] Límite semanal alcanzado. Limpiando cambios a medias y deteniendo.",
                flush=True,
            )
            reset_dirty_worktree()
            sys.exit(0)

        # Detección de límite de 5 horas
        if re.search(r"5.?hour|rate limit|quota exceeded|try again in", output, re.IGNORECASE):
            print(
                f"[WATCHDOG {now()}] Límite de 5h alcanzado. Limpiando worktree y esperando 30 min...",
                flush=True,
            )
            reset_dirty_worktree()
            time.sleep(1800)
            continue

        if returncode != 0:
            print(
                f"[WATCHDOG {now()}] Error inesperado (código {returncode}). Pausa de 60s antes de reintentar.",
                flush=True,
            )
            time.sleep(60)
        else:
            print(
                f"[WATCHDOG {now()}] Sesión completada. Pausa de 10s antes de la siguiente tarea.",
                flush=True,
            )
            time.sleep(10)

    print(f"[WATCHDOG {now()}] Todas las tareas de PLAN.md están completadas.", flush=True)


if __name__ == "__main__":
    run_loop()