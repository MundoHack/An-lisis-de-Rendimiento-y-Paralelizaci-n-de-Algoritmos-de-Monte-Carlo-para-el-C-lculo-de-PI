import subprocess
import csv
import shlex

# --- parámetros de benchmark ---
# MODIFICADO: Ajustado a los valores de trials que solicitaste.
trials_set = {
    "dart": [1_000_000, 5_000_000, 10_000_000],
    "needle": [500_000, 1_000_000, 5_000_000],
}
workers_set = [1, 2, 4, 8]  # puedes agregar 16 si tu CPU lo soporta

def run_command(alg, mode, trials, workers, L=None, D=None):
    # Asegúrate de que el ejecutable se llame 'montepi' o cambia el nombre aquí
    cmd = f"/usr/bin/time -v ./montepi -a {alg} -m {mode} -n {trials} -w {workers}"
    if L is not None and D is not None:
        cmd += f" -L {L} -D {D}"

    print(f"Ejecutando: {cmd}")
    proc = subprocess.run(shlex.split(cmd), capture_output=True, text=True)

    # --- MODIFICACIÓN CLAVE: VERIFICACIÓN DE ERRORES ---
    # Si el returncode no es 0, el programa en C falló.
    if proc.returncode != 0:
        print(f"\n!!!!!! ERROR AL EJECUTAR EL COMANDO !!!!!!")
        print(f"Comando: {cmd}")
        print(f"Código de retorno: {proc.returncode}")
        print("\n--- Salida de Error (stderr) ---")
        print(proc.stderr)
        print("------------------------------------")
        # Devolvemos None para indicar que esta ejecución falló y no debe ser guardada.
        return None

    # salida de montepi
    output = proc.stdout.strip()
    # estadísticas de /usr/bin/time
    stats = proc.stderr.strip().splitlines()

    real_time, user_time, sys_time, max_rss = None, None, None, None
    for line in stats:
        if "Elapsed (wall clock) time" in line:
            real_time = line.split(': ')[-1].strip()
        elif "User time (seconds)" in line:
            user_time = float(line.split(":")[-1].strip())
        elif "System time (seconds)" in line:
            sys_time = float(line.split(":")[-1].strip())
        elif "Maximum resident set size" in line:
            max_rss = int(line.split(":")[-1].strip())

    if real_time is None:
        print(f"ADVERTENCIA: No se pudo extraer el tiempo para el comando: {cmd}")
        print("Salida de error del proceso:")
        print(proc.stderr)


    return {
        "algorithm": alg,
        "mode": mode,
        "trials": trials,
        "workers": workers,
        "L": L,
        "D": D,
        "real_time": real_time,
        "user_time": user_time,
        "sys_time": sys_time,
        "max_rss": max_rss,
        "raw_output": output,
    }

if __name__ == "__main__":
    results = []
    all_modes = ["serial", "threads", "forks"]

    # --- LÓGICA DE BUCLE MEJORADA ---
    # Algoritmo Dartboard
    for trials in trials_set["dart"]:
        for mode in all_modes:
            current_workers = [1] if mode == 'serial' else workers_set
            for w in current_workers:
                result = run_command("dart", mode, trials, w)
                if result: # Solo añadir si la ejecución fue exitosa
                    results.append(result)

    # Algoritmo Buffon Needle
    for trials in trials_set["needle"]:
        for mode in all_modes:
            current_workers = [1] if mode == 'serial' else workers_set
            for w in current_workers:
                result = run_command("needle", mode, trials, w, 1.0, 2.0)
                if result: # Solo añadir si la ejecución fue exitosa
                    results.append(result)
    
    if not results:
        print("\nError: No se generaron resultados válidos. Revisa los mensajes de error de arriba.")
        exit()

    # Guardar resultados en CSV
    with open("benchmarks.csv", "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=results[0].keys())
        writer.writeheader()
        writer.writerows(results)

    print("\n✅ Resultados guardados en benchmarks.csv")

