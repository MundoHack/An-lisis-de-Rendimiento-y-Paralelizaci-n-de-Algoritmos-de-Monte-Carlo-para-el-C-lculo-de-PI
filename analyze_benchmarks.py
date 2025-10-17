import pandas as pd
import matplotlib.pyplot as plt
import numpy as np

# Cargar el CSV generado por run_benchmarks.py
try:
    df = pd.read_csv("benchmarks.csv")
except FileNotFoundError:
    print("Error: No se encontró el archivo 'benchmarks.csv'.")
    print("Por favor, ejecuta primero el script 'run_benchmarks.py' para generar los datos.")
    exit()

# Convertir real_time a segundos (si viene como string "h:mm:ss.ss" o "m:ss.ss")
def parse_time(t):
    if isinstance(t, str):
        try:
            parts = t.split(':')
            if len(parts) == 1:
                return float(parts[0])
            elif len(parts) == 2: # mm:ss.ss
                return float(parts[0]) * 60 + float(parts[1])
            elif len(parts) == 3: # hh:mm:ss.ss
                return float(parts[0]) * 3600 + float(parts[1]) * 60 + float(parts[2])
        except (ValueError, IndexError):
            return None
    return t

df["real_time_sec"] = df["real_time"].apply(parse_time)

# --- Graficar tiempo vs workers (CORREGIDO para múltiples trials) ---
for alg in df["algorithm"].unique():
    subset_alg = df[df["algorithm"] == alg]
    plt.figure(figsize=(10, 6))

    # Agrupar por modo y trials para graficar líneas separadas y claras
    for (mode, trials), group in subset_alg.groupby(["mode", "trials"]):
        label = f"{mode} ({trials / 1e6:.0f}M trials)"
        if mode == 'serial':
            plt.scatter(group["workers"], group["real_time_sec"], label=label, s=80)
        else:
            plt.plot(group["workers"], group["real_time_sec"], marker="o", linestyle="-", label=label)

    plt.xlabel("Número de Workers")
    plt.ylabel("Tiempo real (s)")
    plt.title(f"Tiempo de Ejecución vs. Workers — {alg}")
    plt.legend()
    plt.grid(True, which='both', linestyle='--', linewidth=0.5)
    plt.xticks(np.unique(df['workers'])) # Asegurar que todos los workers aparezcan en el eje x
    plt.savefig(f"tiempo_vs_workers_{alg}.png")
    plt.close()

# --- Calcular Speedup y Eficiencia (LÓGICA CORREGIDA) ---
results = []
for alg in df["algorithm"].unique():
    # Iterar por cada número de trials para usar la línea base correcta
    for t in df[df["algorithm"] == alg]["trials"].unique():
        subset = df[(df["algorithm"] == alg) & (df["trials"] == t)].copy()
        
        serial_run = subset[subset["mode"] == "serial"]
        if serial_run.empty or serial_run["real_time_sec"].isnull().any():
            print(f"Advertencia: No se encontró una ejecución 'serial' válida para {alg} con {t} trials. Se omitirá el cálculo de speedup.")
            continue
        
        serial_time = serial_run["real_time_sec"].iloc[0]
        
        if serial_time > 0:
            subset["speedup"] = serial_time / subset["real_time_sec"]
            subset["efficiency"] = subset["speedup"] / subset["workers"]
            results.append(subset)

if results:
    df2 = pd.concat(results)
else:
    print("Error: No se pudieron calcular speedup/eficiencia. No hay datos seriales válidos.")
    df2 = pd.DataFrame()

# --- Graficar Speedup y Eficiencia (GRÁFICAS CORREGIDAS) ---
if not df2.empty:
    metrics = ["speedup", "efficiency"]
    for metric in metrics:
        for alg in df2["algorithm"].unique():
            subset_alg = df2[df2["algorithm"] == alg]
            plt.figure(figsize=(10, 6))
            
            workers = sorted(subset_alg["workers"].unique())
            # Línea ideal
            if metric == "speedup":
                plt.plot(workers, workers, linestyle='--', color='gray', label='Speedup Ideal')
                plt.ylabel("Speedup (Aceleración)")
            else: # efficiency
                plt.plot(workers, [1.0] * len(workers), linestyle='--', color='gray', label='Eficiencia Ideal (1.0)')
                plt.ylabel("Eficiencia")
                plt.ylim(0, 1.2) # La eficiencia no debería pasar de 1

            for (mode, trials), group in subset_alg.groupby(["mode", "trials"]):
                if mode == 'serial': continue
                label = f"{mode} ({trials / 1e6:.0f}M trials)"
                plt.plot(group["workers"], group[metric], marker="o", label=label)
            
            plt.xlabel("Número de Workers")
            plt.title(f"{metric.capitalize()} vs. Workers — {alg}")
            plt.legend()
            plt.grid(True, which='both', linestyle='--', linewidth=0.5)
            plt.xticks(workers)
            plt.savefig(f"{metric}_vs_workers_{alg}.png")
            plt.close()

    print("✅ Gráficas generadas correctamente.")
else:
    print("No se generaron gráficas de speedup/eficiencia.")