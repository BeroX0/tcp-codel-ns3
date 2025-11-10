import pandas as pd
import matplotlib.pyplot as plt

# 1) Load the CSV
df = pd.read_csv("results/summary.csv")

# 2) Average over seeds so we get one row per (tcp, qdisc, rttMs, rateMbps)
agg = (
    df.groupby(["tcp", "qdisc", "rttMs", "rateMbps"])
      .agg(
          goodput_sum_Mbps=("goodput_sum_Mbps", "mean"),
          mean_delay_ms=("mean_delay_ms", "mean"),
          loss_pct=("loss_pct", "mean"),
          fairness=("fairness", "mean"),
      )
      .reset_index()
)

# 3) Define metrics to plot
metrics = {
    "goodput_sum_Mbps": "Total goodput [Mb/s]",
    "mean_delay_ms": "Mean delay [ms]",
    "loss_pct": "Loss [%]",
    "fairness": "Jain fairness [-]",
}

rates = sorted(agg["rateMbps"].unique())

# 4) For each bottleneck rate, plot metric vs RTT with lines for each (tcp, qdisc)
for rate in rates:
    subset_rate = agg[agg["rateMbps"] == rate]

    for metric, ylabel in metrics.items():
        plt.figure()
        # group by (tcp, qdisc) so each combo gets its own line
        for (tcp, qdisc), sub in subset_rate.groupby(["tcp", "qdisc"]):
            sub = sub.sort_values("rttMs")
            label = f"{tcp}-{qdisc}"
            plt.plot(sub["rttMs"], sub[metric], marker="o", label=label)

        plt.xlabel("RTT [ms]")
        plt.ylabel(ylabel)
        plt.title(f"{ylabel} vs RTT (rate = {rate} Mb/s)")
        plt.grid(True)
        plt.legend()
        out_name = f"results/{metric}_vs_rtt_rate{rate}.png"
        plt.savefig(out_name, dpi=150, bbox_inches="tight")
        plt.close()

print("Plots written to results/*.png")
