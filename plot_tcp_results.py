# plot_tcp_results.py
# Requires: pandas, matplotlib
# Usage: python3 plot_tcp_results.py
import pandas as pd
import matplotlib.pyplot as plt
import glob
import os

# Helper to extract variant name from filename pattern
def variant_from_cwnd_file(path):
    b = os.path.basename(path)
    # expected cwnd_trace_<variant>.csv
    return b.replace("cwnd_trace_", "").replace(".csv", "")

def variant_from_flow_file(path):
    b = os.path.basename(path)
    # expected flow_stats_<variant>.csv
    return b.replace("flow_stats_", "").replace(".csv", "")

# 1) congestion window vs time
cwnd_files = sorted(glob.glob("cwnd_trace_*.csv"))
if len(cwnd_files) == 0:
    print("No cwnd_trace_*.csv files found in current directory.")
else:
    plt.figure(figsize=(10,6))
    for f in cwnd_files:
        try:
            df = pd.read_csv(f)
            name = variant_from_cwnd_file(f)
            # Use time_s and new_cwnd columns
            if "time_s" in df.columns and "new_cwnd" in df.columns:
                plt.plot(df["time_s"], df["new_cwnd"], label=name)
            else:
                # fallback: try using second and fourth columns
                plt.plot(df.iloc[:,0], df.iloc[:,3], label=name)
        except Exception as e:
            print("Error reading", f, e)
    plt.xlabel("Time (s)")
    plt.ylabel("Congestion Window (units reported by ns-3)")
    plt.title("TCP Congestion Window vs Time")
    plt.grid(True)
    plt.legend()
    plt.tight_layout()
    plt.savefig("cwnd_vs_time.png", dpi=300)
    plt.show()

# 2) cumulative packets dropped vs time (from flow_stats_<variant>.csv)
flow_files = sorted(glob.glob("flow_stats_*.csv"))
if len(flow_files) == 0:
    print("No flow_stats_*.csv files found (run the simulation for variants first).")
else:
    plt.figure(figsize=(10,6))
    for f in flow_files:
        try:
            df = pd.read_csv(f)
            name = variant_from_flow_file(f)
            if "time_s" in df.columns and "total_lost" in df.columns:
                plt.plot(df["time_s"], df["total_lost"], label=name)
            else:
                # fallback if column names differ
                plt.plot(df.iloc[:,0], df.iloc[:,1], label=name)
        except Exception as e:
            print("Error reading", f, e)
    plt.xlabel("Time (s)")
    plt.ylabel("Cumulative Packets Dropped")
    plt.title("Cumulative Packets Dropped vs Time (per TCP variant)")
    plt.grid(True)
    plt.legend()
    plt.tight_layout()
    plt.savefig("packets_dropped_vs_time.png", dpi=300)
    plt.show()

# 3) cumulative bytes received vs time (from flow_stats_<variant>.csv)
if len(flow_files) > 0:
    plt.figure(figsize=(10,6))
    for f in flow_files:
        try:
            df = pd.read_csv(f)
            name = variant_from_flow_file(f)
            if "time_s" in df.columns and "total_rx_bytes" in df.columns:
                plt.plot(df["time_s"], df["total_rx_bytes"], label=name)
            else:
                # fallback if column names differ
                plt.plot(df.iloc[:,0], df.iloc[:,2], label=name)
        except Exception as e:
            print("Error reading", f, e)
    plt.xlabel("Time (s)")
    plt.ylabel("Cumulative Bytes Received")
    plt.title("Cumulative Bytes Received vs Time (per TCP variant)")
    plt.grid(True)
    plt.legend()
    plt.tight_layout()
    plt.savefig("bytes_received_vs_time.png", dpi=300)
    plt.show()

# 4) Also aggregate final totals (bar charts) for convenient report figures
summary_files = sorted(glob.glob("summary_*.csv"))
if len(summary_files) > 0:
    drops = []
    bytesr = []
    variants = []
    for f in summary_files:
        try:
            df = pd.read_csv(f)
            if "TCP" in df.columns and "TotalDrops" in df.columns and "TotalBytes" in df.columns:
                variants.append(df["TCP"][0])
                drops.append(int(df["TotalDrops"][0]))
                bytesr.append(int(df["TotalBytes"][0]))
        except Exception as e:
            print("Error reading", f, e)
    if variants:
        plt.figure(figsize=(8,5))
        plt.bar(variants, drops)
        plt.title("Cumulative Packets Dropped (final)")
        plt.xlabel("TCP Variant")
        plt.ylabel("Packets Dropped")
        plt.tight_layout()
        plt.savefig("packets_dropped_final.png", dpi=300)
        plt.show()

        plt.figure(figsize=(8,5))
        plt.bar(variants, bytesr)
        plt.title("Cumulative Bytes Received (final)")
        plt.xlabel("TCP Variant")
        plt.ylabel("Bytes")
        plt.tight_layout()
        plt.savefig("bytes_received_final.png", dpi=300)
        plt.show()

print("All done — plots saved as PNG files in current directory.")