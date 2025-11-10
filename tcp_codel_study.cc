#include "ns3/core-module.h"
#include "ns3/internet-module.h"
#include "ns3/point-to-point-module.h"
#include "ns3/traffic-control-module.h"
#include "ns3/traffic-control-layer.h"
#include "ns3/queue-disc.h"
#include "ns3/applications-module.h"
#include "ns3/flow-monitor-module.h"
#include "ns3/point-to-point-layout-module.h"
#include "ns3/ipv4-global-routing-helper.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace ns3;

static std::string ToLower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c){ return std::tolower(c); });
  return s;
}

// Find the NetDevice on a node whose IPv4 interface belongs to (subnet, mask)
static Ptr<NetDevice> FindDeviceOnSubnet(Ptr<Node> node, Ipv4Address subnet, Ipv4Mask mask)
{
  Ptr<Ipv4> ipv4 = node->GetObject<Ipv4>();
  for (uint32_t i = 0; i < ipv4->GetNInterfaces(); ++i)
  {
    for (uint32_t j = 0; j < ipv4->GetNAddresses(i); ++j)
    {
      Ipv4InterfaceAddress ifa = ipv4->GetAddress(i, j);
      Ipv4Address addr = ifa.GetLocal();
      if (addr == Ipv4Address("0.0.0.0")) continue;
      if ( (addr.Get() & mask.Get()) == (subnet.Get() & mask.Get()) )
      {
        return ipv4->GetNetDevice(i);
      }
    }
  }
  return nullptr;
}

int main (int argc, char *argv[])
{
  // ---- Factors (override via --arg=value) ----
  std::string tcp = "Cubic";         // Cubic | NewReno
  std::string qdisc = "CoDel";       // CoDel | DropTail
  uint32_t rttMs = 25;               // approximate end-to-end RTT
  uint32_t rateMbps = 25;            // bottleneck capacity
  uint32_t nFlows = 2;               // long TCP flows (left -> right)
  double duration = 60.0;            // seconds
  uint32_t seed = 1;                 // RNG run number
  std::string outPrefix = "results"; // FlowMonitor XML dir/prefix
  std::string maxSize = "100p";      // QueueDisc MaxSize (e.g., 100p or 1MB)

  CommandLine cmd;
  cmd.AddValue("tcp", "TCP variant: Cubic or NewReno", tcp);
  cmd.AddValue("qdisc", "Queue discipline: CoDel or DropTail", qdisc);
  cmd.AddValue("rttMs", "Approx end-to-end RTT in ms", rttMs);
  cmd.AddValue("rateMbps", "Bottleneck rate in Mb/s", rateMbps);
  cmd.AddValue("nFlows", "Number of long-lived TCP flows", nFlows);
  cmd.AddValue("duration", "Simulation time (s)", duration);
  cmd.AddValue("seed", "RNG run number", seed);
  cmd.AddValue("outPrefix", "Output prefix/dir for FlowMonitor XML", outPrefix);
  cmd.AddValue("maxSize", "QueueDisc MaxSize (e.g., 100p or 1MB)", maxSize);
  cmd.Parse(argc, argv);

  // Deterministic RNG
  RngSeedManager::SetSeed(12345);
  RngSeedManager::SetRun(seed);

  // Select TCP (no variant headers needed)
  std::string tcpName = (ToLower(tcp) == "cubic") ? "ns3::TcpCubic" : "ns3::TcpNewReno";
  Config::SetDefault("ns3::TcpL4Protocol::SocketType",
                     TypeIdValue(TypeId::LookupByName(tcpName)));
  Config::SetDefault("ns3::TcpSocket::SegmentSize", UintegerValue(1448)); // ~1500B MTU

  // OPTIONAL: enable FlowMonitor histograms (for percentiles)
  Config::SetDefault("ns3::FlowMonitor::DelayBinWidth",  DoubleValue(0.001));
  Config::SetDefault("ns3::FlowMonitor::JitterBinWidth", DoubleValue(0.001));
  Config::SetDefault("ns3::FlowMonitor::PacketSizeBinWidth", DoubleValue(20));

  // Access links
  PointToPointHelper access;
  access.SetDeviceAttribute("DataRate", StringValue("100Mbps"));
  access.SetChannelAttribute("Delay", StringValue("1ms"));
  access.SetQueue("ns3::DropTailQueue<Packet>");

  // Bottleneck link
  PointToPointHelper bottleneck;
  std::ostringstream rate; rate << rateMbps << "Mbps";
  bottleneck.SetDeviceAttribute("DataRate", StringValue(rate.str()));
  std::ostringstream bdel; bdel << (rttMs/2) << "ms"; // each half ≈ rtt/2
  bottleneck.SetChannelAttribute("Delay", StringValue(bdel.str()));
  bottleneck.SetQueue("ns3::DropTailQueue<Packet>");

  // Dumbbell topology
  PointToPointDumbbellHelper dumbbell(nFlows, access, nFlows, access, bottleneck);

  // Internet + addresses (use disjoint /24s to avoid collisions)
  InternetStackHelper stack; dumbbell.InstallStack(stack);
  Ipv4AddressHelper leftIp, rightIp, coreIp;
  leftIp.SetBase ("10.1.1.0", "255.255.255.0");
  rightIp.SetBase("10.2.1.0", "255.255.255.0");
  coreIp.SetBase ("10.3.1.0", "255.255.255.0");
  dumbbell.AssignIpv4Addresses(leftIp, rightIp, coreIp);
  Ipv4GlobalRoutingHelper::PopulateRoutingTables();

  // Find the two router-to-router (bottleneck) devices by subnet match
  Ptr<NetDevice> devL = FindDeviceOnSubnet(dumbbell.GetLeft(),  Ipv4Address("10.3.1.0"), Ipv4Mask("255.255.255.0"));
  Ptr<NetDevice> devR = FindDeviceOnSubnet(dumbbell.GetRight(), Ipv4Address("10.3.1.0"), Ipv4Mask("255.255.255.0"));
  NS_ABORT_MSG_IF(devL == nullptr || devR == nullptr, "Could not find bottleneck devices");

  // If a root qdisc already exists, remove it first
  for (Ptr<NetDevice> dev : std::vector<Ptr<NetDevice>>{devL, devR}) {
    Ptr<TrafficControlLayer> tc = dev->GetNode()->GetObject<TrafficControlLayer>();
    if (tc) {
      Ptr<QueueDisc> existing = tc->GetRootQueueDiscOnDevice(dev);
      if (existing) {
        tc->DeleteRootQueueDiscOnDevice(dev);
      }
    }
  }

  // Install the desired QueueDisc on the bottleneck only
  NetDeviceContainer bn; bn.Add(devL); bn.Add(devR);
  TrafficControlHelper tch;
  if (ToLower(qdisc) == "codel") {
    tch.SetRootQueueDisc("ns3::CoDelQueueDisc", "MaxSize", StringValue(maxSize));
  } else {
    tch.SetRootQueueDisc("ns3::FifoQueueDisc", "MaxSize", StringValue(maxSize));
  }
  tch.Install(bn);

  // Long-lived TCP flows (left i -> right i)
  uint16_t basePort = 5000;
  ApplicationContainer sinks, sources;
  for (uint32_t i = 0; i < nFlows; ++i)
  {
    Address sinkAddr(InetSocketAddress(dumbbell.GetRightIpv4Address(i), basePort + i));
    PacketSinkHelper sinkHelper("ns3::TcpSocketFactory", sinkAddr);
    sinks.Add(sinkHelper.Install(dumbbell.GetRight(i)));

    BulkSendHelper bulk("ns3::TcpSocketFactory", sinkAddr);
    bulk.SetAttribute("MaxBytes", UintegerValue(0)); // unlimited
    sources.Add(bulk.Install(dumbbell.GetLeft(i)));
  }
  sinks.Start(Seconds(0.0));
  sources.Start(Seconds(0.5));
  sinks.Stop(Seconds(duration));
  sources.Stop(Seconds(duration));

  // FlowMonitor
  FlowMonitorHelper fmHelper;
  Ptr<FlowMonitor> fm = fmHelper.InstallAll();

  Simulator::Stop(Seconds(duration));
  Simulator::Run();

  // Per-flow goodput
  std::vector<double> goodputs;
  for (uint32_t i = 0; i < sinks.GetN(); ++i) {
    Ptr<PacketSink> sink = DynamicCast<PacketSink>(sinks.Get(i));
    double bits = static_cast<double>(sink->GetTotalRx()) * 8.0;
    double mbps = (bits / duration) / 1e6;
    goodputs.push_back(mbps);
  }
  // Jain’s fairness
  double sum = 0.0, sumsq = 0.0;
  for (double x : goodputs){ sum += x; sumsq += x*x; }
  double jain = (sum > 0.0) ? (sum*sum) / (goodputs.size()*sumsq + 1e-12) : 0.0;

  // One-line summary
  std::cout << "SUMMARY,"
            << "tcp=" << tcp
            << ",qdisc=" << qdisc
            << ",rttMs=" << rttMs
            << ",rateMbps=" << rateMbps
            << ",nFlows=" << nFlows
            << ",seed=" << seed
            << ",duration=" << duration
            << ",fairness=" << jain;
  for (uint32_t i=0;i<goodputs.size();++i) std::cout << ",goodput" << i << "=" << goodputs[i];
  std::cout << std::endl;

  // Save FlowMonitor XML
  std::ostringstream xml;
  xml << outPrefix << "/fm-" << tcp << "-" << qdisc
      << "-rtt" << rttMs << "-rate" << rateMbps
      << "-seed" << seed << ".xml";
  fm->SerializeToXmlFile(xml.str(), true, true);

  Simulator::Destroy();
  return 0;
}
