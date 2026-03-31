// ============================
// File: tcp_congestion.cc  (Place in ns-3-dev/scratch/)
// Build/Run examples:
//   ./ns3 run "scratch/tcp_congestion.cc --tcpType=ns3::TcpVeno"
//   ./ns3 run "scratch/tcp_congestion.cc --tcpType=ns3::TcpHybla"
// Variants to test: TcpVeno, TcpHybla, TcpNewReno, TcpHighSpeed, TcpVegas, TcpWestwood
// ----------------------------
// Topology: N0---(1Mbps/10ms DropTail, BDP-sized queue)---N1
// - FTP over TCP from N0->N1 (BulkSend)
// - 5 UDP CBR flows as specified (rates, timings)
// - Records cwnd over time to CSV via trace sources
// - Uses FlowMonitor to write XML per variant (drops/throughput analysis offline)
// - Simulation time: 2.0 s (per problem statement)
// ============================

#include "ns3/applications-module.h"
#include "ns3/core-module.h"
#include "ns3/flow-monitor-module.h"
#include "ns3/internet-module.h"
#include "ns3/network-module.h"
#include "ns3/point-to-point-module.h"
#include <fstream>
#include <sstream>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("TCPComparison");

// Trace cwnd changes for all TCP sockets on Node 0
static void CwndTracer(std::string context, uint32_t oldCwnd, uint32_t newCwnd)
{
  static std::ofstream ofs("cwnd_trace.csv", std::ios::out | std::ios::trunc);
  static bool header = false;
  if (!header) { ofs << "time_s,context,old_cwnd,new_cwnd\n"; header = true; }
  ofs << Simulator::Now().GetSeconds() << "," << context << ","
      << oldCwnd << "," << newCwnd << "\n";

NS_LOG_INFO(Simulator::Now().GetSeconds() << "s: cwnd changed "
               << oldCwnd << " -> " << newCwnd << " [" << context << "]");
}

// Function to connect to all TCP sockets dynamically
static void ConnectCwndTrace()
{
  Config::Connect("/NodeList/0/$ns3::TcpL4Protocol/SocketList/*/CongestionWindow",
                  MakeCallback(&CwndTracer));
}


int main(int argc, char* argv[])
{
    LogComponentEnable("TCPComparison", LOG_LEVEL_INFO);

  std::string tcpType = "ns3::TcpVeno";
  double simEnd = 2.0;

  CommandLine cmd;
  cmd.AddValue("tcpType", "TCP variant (ns3::TcpVeno|ns3::TcpHybla|...)", tcpType);
  cmd.AddValue("simEnd", "Simulation end time (seconds)", simEnd);
  cmd.Parse(argc, argv);

  // Set TCP variant
  Config::SetDefault("ns3::TcpL4Protocol::SocketType", StringValue(tcpType));
  NS_LOG_INFO("Selected TCP Variant: " << tcpType);

  // Build topology
  NodeContainer nodes; nodes.Create(2);
  NS_LOG_INFO("Creating 2-node topology with 1Mbps, 10ms delay link and 10p queue");


  // Compute BDP queue size: bandwidth * RTT / packetSize
  // Here: 1 Mbps, 10ms one-way => 20ms RTT; assume 1KB packets (~8Kb)
  // BDP ~ 1e6 bps * 0.02 s = 20000 bits ~= 2500 bytes ~ ~2.5 pkts -> pick small queue
  // We'll explicitly set queue in packets as per spec.
  PointToPointHelper p2p;
  p2p.SetDeviceAttribute("DataRate", StringValue("1Mbps"));
  p2p.SetChannelAttribute("Delay", StringValue("10ms"));
  p2p.SetQueue("ns3::DropTailQueue", "MaxSize", StringValue("10p")); // as instructed

  NetDeviceContainer devs = p2p.Install(nodes);

  InternetStackHelper stack; stack.Install(nodes);
  Ipv4AddressHelper addr; addr.SetBase("10.1.1.0", "255.255.255.0");
  Ipv4InterfaceContainer ifs = addr.Assign(devs);

  // FTP over TCP (BulkSend)
  uint16_t tcpPort = 9000;
  PacketSinkHelper sinkTcp("ns3::TcpSocketFactory",
                           InetSocketAddress(Ipv4Address::GetAny(), tcpPort));
  ApplicationContainer sinkApp = sinkTcp.Install(nodes.Get(1));
  sinkApp.Start(Seconds(0.0));
  sinkApp.Stop(Seconds(simEnd));
  NS_LOG_INFO("Starting BulkSend FTP over TCP at port " << tcpPort);

  BulkSendHelper ftp("ns3::TcpSocketFactory",
                     InetSocketAddress(ifs.GetAddress(1), tcpPort));
  ftp.SetAttribute("MaxBytes", UintegerValue(0)); // unlimited
  ApplicationContainer ftpApp = ftp.Install(nodes.Get(0));
  ftpApp.Start(Seconds(0.0));
  ftpApp.Stop(Seconds(simEnd));

  // 5 CBR UDP flows per timing spec, each 500 Kbps, pkt size 1024
  uint16_t baseUdpPort = 9100;
  OnOffHelper cbr("ns3::UdpSocketFactory",
                  Address()); // target set per-flow
  cbr.SetAttribute("DataRate", StringValue("500kbps"));
  cbr.SetAttribute("PacketSize", UintegerValue(1024));
  NS_LOG_INFO("Adding 5 UDP CBR flows with 500kbps each");

  auto makeCbr = [&](double start, double stop, uint16_t port) {
    ApplicationContainer s;
    Address sinkAddr = InetSocketAddress(ifs.GetAddress(1), port);
    cbr.SetAttribute("Remote", AddressValue(sinkAddr));
    s = cbr.Install(nodes.Get(0));
    s.Start(Seconds(start));
    s.Stop(Seconds(stop));
    PacketSinkHelper sinkU("ns3::UdpSocketFactory",
                           InetSocketAddress(Ipv4Address::GetAny(), port));
    ApplicationContainer r = sinkU.Install(nodes.Get(1));
    r.Start(Seconds(0.0));
    r.Stop(Seconds(simEnd));
  };

  // Timings from the problem statement
  makeCbr(0.3, 2.0, baseUdpPort + 1); // CBR1
  makeCbr(0.5, 2.0, baseUdpPort + 2); // CBR2
  makeCbr(0.7, 1.1, baseUdpPort + 3); // CBR3
  makeCbr(0.8, 1.5, baseUdpPort + 4); // CBR4
  makeCbr(1.0, 1.6, baseUdpPort + 5); // CBR5

  // Trace cwnd on all TCP sockets of node 0 (sender)
  // This connects to every TcpSocketBase's CongestionWindow trace source
  Simulator::Schedule(Seconds(0.1), &ConnectCwndTrace);

  // Flow monitor to capture drops/throughput, will serialize to XML
  FlowMonitorHelper fm; Ptr<FlowMonitor> monitor = fm.InstallAll();

  Simulator::Stop(Seconds(simEnd));
  Simulator::Run();

  // Write flowmonitor xml named by variant
  std::string safe = tcpType;
  for (auto &ch : safe) { if (ch == ':' || ch == ':' || ch=='<' || ch=='>' || ch=='/' || ch=='\\') ch='_'; }
  monitor->SerializeToXmlFile("tcp_" + safe + ".xml", true, true);

  // Print simple totals for convenience
  Ptr<Ipv4FlowClassifier> classifier =
      DynamicCast<Ipv4FlowClassifier>(fm.GetClassifier());
  std::map<FlowId, FlowMonitor::FlowStats> stats = monitor->GetFlowStats();
  uint64_t totalDrops = 0, totalRxBytes = 0;
  for (auto const &it : stats)
  {
    totalDrops += it.second.lostPackets;
    totalRxBytes += it.second.rxBytes;
  }
  std::cout << "== TCP Variant: " << tcpType << " ==\n";
  std::cout << "Cumulative packets dropped: " << totalDrops << "\n";
  std::cout << "Cumulative bytes received : " << totalRxBytes << "\n";

  Simulator::Destroy();
  return 0;
}