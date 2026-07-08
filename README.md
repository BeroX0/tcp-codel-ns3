# TCP Cubic vs NewReno with CoDel and DropTail in ns-3

This folder contains the ns-3 simulation and analysis scripts used in the project
“TCP Cubic vs NewReno with CoDel and DropTail: An ns-3 Study of Delay, Loss and Fairness”.

## Requirements

- ns-3.46.1 (tested on Ubuntu 24.04)
- Python 3 with 'pandas' and 'matplotlib' installed

## Files

- 'tcp_codel_study.cc' – ns-3 C++ simulation (put this file in the 'scratch/' directory of ns-3).
- 'parse_flowmon.py' – parses FlowMonitor XML files and creates 'summary.csv'.
- 'plot_results.py' – reads 'summary.csv' and generates result figures.
- 'summary.csv' – example output with aggregated results (optional).

## How to build and run the simulation

1. Copy 'tcp_codel_study.cc' into the 'scratch/' directory of your ns-3.46.1 tree.

2. From the ns-3 root directory, build:

   '''bash
   ./ns3 build

3. Run one example simulation:

  ./ns3 run "tcp_codel_study --tcp=Cubic --qdisc=CoDel --rttMs=25 --rateMbps=25 --duration=60 --seed=1 --outPrefix=results"

This prints a SUMMARY,... line and writes a FlowMonitor XML file into results/.

To repeat all parameter combinations, use the shell loop from the report and collect all output in /report

## How to analyse the results

1. Parse FlowMonitor XML and build summary.csv:

  python3 results/parse_flowmon.py

2. Generate the figures:

  python3 results/plot_results.py

The figures are saved in results/ as PNG files.
