import os, glob, re, csv
import xml.etree.ElementTree as ET

# --- 1) Read SUMMARY lines (goodput + fairness) ---
summ = {}
try:
    with open("results/summary.log", "r") as f:
        for line in f:
            if not line.startswith("SUMMARY,"):
                continue
            parts = dict(p.split("=", 1) for p in line.strip().split(",")[1:])
            key = (parts["tcp"], parts["qdisc"], parts["rttMs"], parts["rateMbps"], parts["seed"])
            gps = [float(v) for k, v in parts.items() if k.startswith("goodput")]
            fairness = float(parts["fairness"])
            summ[key] = {"fairness": fairness, "goodputs": gps}
except FileNotFoundError:
    print("No results/summary.log found")
    summ = {}

rows = []

def parse_delay_sum(value: str) -> float:
    """
    delaySum is like '+4.84766e+12ns'.
    Strip the 'ns' and parse the number as float (nanoseconds).
    """
    v = value.strip()
    if v.endswith("ns"):
        v = v[:-2]
    if not v:
        return 0.0
    return float(v)

# --- 2) Parse each FlowMonitor XML file ---
for path in glob.glob("results/fm-*.xml"):
    fname = os.path.basename(path)
    m = re.match(r"fm-(\w+)-(\w+)-rtt(\d+)-rate(\d+)-seed(\d+)\.xml", fname)
    if not m:
        # unexpected filename format, skip
        continue

    tcp, qdisc, rtt, rate, seed = m.groups()
    key = (tcp, qdisc, rtt, rate, seed)

    tree = ET.parse(path)
    root = tree.getroot()

    delay_sum_ns = 0.0
    rx_packets = 0
    lost_packets = 0

    # each Flow element has attributes with stats
    for flow in root.iter("Flow"):
        rxp = int(flow.get("rxPackets", "0"))
        rx_packets += rxp
        delay_sum_ns += parse_delay_sum(flow.get("delaySum", "0.0"))
        lost_packets += int(flow.get("lostPackets", "0"))

    # mean delay in ms (delaySum is nanoseconds)
    if rx_packets > 0:
        mean_delay_ms = (delay_sum_ns / rx_packets) * 1e-6
    else:
        mean_delay_ms = 0.0

    total = rx_packets + lost_packets
    if total > 0:
        loss_pct = 100.0 * lost_packets / total
    else:
        loss_pct = 0.0

    fairness = summ.get(key, {}).get("fairness", None)
    goodputs = summ.get(key, {}).get("goodputs", [])
    goodput_sum = sum(goodputs)

    row = {
        "tcp": tcp,
        "qdisc": qdisc,
        "rttMs": int(rtt),
        "rateMbps": int(rate),
        "seed": int(seed),
        "goodput_sum_Mbps": goodput_sum,
        "mean_delay_ms": mean_delay_ms,
        "loss_pct": loss_pct,
        "fairness": fairness,
    }
    rows.append(row)

rows.sort(key=lambda r: (r["tcp"], r["qdisc"], r["rttMs"], r["rateMbps"], r["seed"]))

out_path = "results/summary.csv"
if rows:
    with open(out_path, "w", newline="") as f:
        fieldnames = ["tcp", "qdisc", "rttMs", "rateMbps", "seed",
                      "goodput_sum_Mbps", "mean_delay_ms", "loss_pct", "fairness"]
        w = csv.DictWriter(f, fieldnames=fieldnames)
        w.writeheader()
        for r in rows:
            w.writerow(r)
    print(f"Wrote {out_path} with {len(rows)} rows")
else:
    print("No rows parsed; check that fm-*.xml files exist in results/")
