#include "ns3/applications-module.h"
#include "ns3/core-module.h"
#include "ns3/internet-module.h"
#include "ns3/network-module.h"
#include "ns3/point-to-point-module.h"
#include "ns3/error-model.h"
#include "ns3/random-variable-stream.h"
#include <deque>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("GBNProtocol");

// ----------------- GBN Header -----------------------
struct GbnHeader
{
    uint8_t seqnum;
    uint16_t checksum;

    GbnHeader(uint8_t s = 0) : seqnum(s) { checksum = seqnum; }
};

// ---------------- Sender Application -----------------
class GbnSenderApp : public Application
{
public:
    GbnSenderApp();
    virtual ~GbnSenderApp();
    void Setup(Ptr<Socket> socket, Address peer, uint32_t totalPackets, uint32_t windowSize);

private:
    virtual void StartApplication(void);
    virtual void StopApplication(void);
    void SendPacket(uint8_t seq);
    void TrySendWindow();
    void PacketReceived(Ptr<Socket> socket);
    void Timeout();

    Ptr<Socket> m_socket;
    Address m_peer;
    uint32_t m_totalPackets;
    uint32_t m_windowSize;
    uint32_t m_base;
    uint32_t m_nextSeqNum;
    EventId m_timerEvent;
    std::deque<Ptr<Packet>> m_packetBuffer;
};

GbnSenderApp::GbnSenderApp()
    : m_socket(0), m_totalPackets(0), m_windowSize(4),
      m_base(0), m_nextSeqNum(0) {}

GbnSenderApp::~GbnSenderApp() { m_socket = 0; }

void GbnSenderApp::Setup(Ptr<Socket> socket, Address peer, uint32_t totalPackets, uint32_t windowSize)
{
    m_socket = socket;
    m_peer = peer;
    m_totalPackets = totalPackets;
    m_windowSize = windowSize;
}

void GbnSenderApp::StartApplication()
{
    m_socket->Bind();
    m_socket->Connect(m_peer);
    m_socket->SetRecvCallback(MakeCallback(&GbnSenderApp::PacketReceived, this));

    // Prepare packets
    for (uint32_t i = 0; i < m_totalPackets; ++i)
    {
        GbnHeader hdr(i % 256);
        Ptr<Packet> pkt = Create<Packet>((uint8_t *)&hdr, sizeof(hdr));
        m_packetBuffer.push_back(pkt);
    }

    TrySendWindow();
}

void GbnSenderApp::StopApplication()
{
    if (m_socket) m_socket->Close();
    Simulator::Cancel(m_timerEvent);
}

void GbnSenderApp::SendPacket(uint8_t seq)
{
    if (seq < m_packetBuffer.size())
    {
        m_socket->Send(m_packetBuffer[seq]);
        NS_LOG_UNCOND("Sender: Sent packet Seq=" << (int)seq << " at " << Simulator::Now().GetSeconds());
    }
}

void GbnSenderApp::TrySendWindow()
{
    while (m_nextSeqNum < m_base + m_windowSize && m_nextSeqNum < m_totalPackets)
    {
        SendPacket(m_nextSeqNum);
        if (m_base == m_nextSeqNum)
        {
            // Start timer for first unACKed packet
            m_timerEvent = Simulator::Schedule(Seconds(2.0), &GbnSenderApp::Timeout, this);
        }
        m_nextSeqNum++;
    }
}

void GbnSenderApp::PacketReceived(Ptr<Socket> socket)
{
    Ptr<Packet> packet = socket->Recv();
    GbnHeader hdr;
    packet->CopyData((uint8_t *)&hdr, sizeof(hdr));

    NS_LOG_UNCOND("Sender: Received ACK for Seq=" << (int)hdr.seqnum << " at " << Simulator::Now().GetSeconds());

    if ((int)hdr.seqnum >= (int)m_base)
    {
        // Slide window
        m_base = hdr.seqnum + 1;
        if (m_base == m_nextSeqNum)
        {
            Simulator::Cancel(m_timerEvent);
        }
        else
        {
            Simulator::Cancel(m_timerEvent);
            m_timerEvent = Simulator::Schedule(Seconds(2.0), &GbnSenderApp::Timeout, this);
        }
        TrySendWindow();
    }
}

void GbnSenderApp::Timeout()
{
    NS_LOG_UNCOND("Sender: Timeout! Retransmitting from Seq=" << m_base << " at " << Simulator::Now().GetSeconds());
    for (uint32_t i = m_base; i < m_nextSeqNum; ++i)
        SendPacket(i);

    m_timerEvent = Simulator::Schedule(Seconds(2.0), &GbnSenderApp::Timeout, this);
}

// ---------------- Receiver Application -----------------
class GbnReceiverApp : public Application
{
public:
    GbnReceiverApp();
    virtual ~GbnReceiverApp();
    void Setup(Ptr<Socket> socket, Ptr<RateErrorModel> em);

private:
    virtual void StartApplication(void);
    virtual void StopApplication(void);
    void HandleRead(Ptr<Socket> socket);

    Ptr<Socket> m_socket;
    uint32_t m_expectedSeq;
    Ptr<RateErrorModel> m_errorModel;
};

GbnReceiverApp::GbnReceiverApp() : m_socket(0), m_expectedSeq(0) {}
GbnReceiverApp::~GbnReceiverApp() { m_socket = 0; }

void GbnReceiverApp::Setup(Ptr<Socket> socket, Ptr<RateErrorModel> em)
{
    m_socket = socket;
    m_errorModel = em;
}

void GbnReceiverApp::StartApplication()
{
    m_socket->Bind();
    m_socket->SetRecvCallback(MakeCallback(&GbnReceiverApp::HandleRead, this));
}

void GbnReceiverApp::StopApplication()
{
    if (m_socket) m_socket->Close();
}

void GbnReceiverApp::HandleRead(Ptr<Socket> socket)
{
    Ptr<Packet> packet;
    Address from;

    while ((packet = socket->RecvFrom(from)))
    {
        bool corrupted = m_errorModel->IsCorrupt(packet);

        GbnHeader hdr;
        packet->CopyData((uint8_t *)&hdr, sizeof(hdr));

        if (corrupted)
        {
            NS_LOG_UNCOND("Receiver: Packet corrupted! Discarding Seq=" << (int)hdr.seqnum);
            continue;
        }

        if (hdr.seqnum == m_expectedSeq)
        {
            NS_LOG_UNCOND("Receiver: Received in-order packet Seq=" << (int)hdr.seqnum);
            m_expectedSeq++;
        }
        else
        {
            NS_LOG_UNCOND("Receiver: Received out-of-order packet Seq=" << (int)hdr.seqnum << ". Expected=" << m_expectedSeq);
        }

        // Send cumulative ACK
        GbnHeader ackHdr(m_expectedSeq - 1);
        Ptr<Packet> ackPkt = Create<Packet>((uint8_t *)&ackHdr, sizeof(ackHdr));
        socket->SendTo(ackPkt, 0, from);
        NS_LOG_UNCOND("Receiver: Sent cumulative ACK=" << (int)ackHdr.seqnum);
    }
}

// -------------------------- MAIN ----------------------------------
int main(int argc, char *argv[])
{
    CommandLine cmd;
    cmd.Parse(argc, argv);

    NodeContainer nodes;
    nodes.Create(2);

    PointToPointHelper pointToPoint;
    pointToPoint.SetDeviceAttribute("DataRate", StringValue("1Mbps"));
    pointToPoint.SetChannelAttribute("Delay", StringValue("10ms"));

    NetDeviceContainer devices = pointToPoint.Install(nodes);

    InternetStackHelper stack;
    stack.Install(nodes);

    Ipv4AddressHelper address;
    address.SetBase("10.1.1.0", "255.255.255.0");
    Ipv4InterfaceContainer interfaces = address.Assign(devices);

    uint16_t port = 9;

    // ------------------ Packet Loss Model ----------------------
    Ptr<RateErrorModel> lossModel = CreateObject<RateErrorModel>();
    lossModel->SetAttribute("ErrorRate", DoubleValue(0.1)); // 10% loss
    lossModel->SetAttribute("ErrorUnit", StringValue("ERROR_UNIT_PACKET"));
    devices.Get(1)->SetAttribute("ReceiveErrorModel", PointerValue(lossModel));

    // ------------------ Receiver ----------------------
    Ptr<Socket> recvSocket = Socket::CreateSocket(nodes.Get(1), TypeId::LookupByName("ns3::UdpSocketFactory"));
    InetSocketAddress local = InetSocketAddress(Ipv4Address::GetAny(), port);
    recvSocket->Bind(local);

    Ptr<GbnReceiverApp> receiverApp = CreateObject<GbnReceiverApp>();
    receiverApp->Setup(recvSocket, lossModel);
    nodes.Get(1)->AddApplication(receiverApp);
    receiverApp->SetStartTime(Seconds(0.0));
    receiverApp->SetStopTime(Seconds(20.0));

    // ------------------ Sender ----------------------
    Ptr<Socket> sendSocket = Socket::CreateSocket(nodes.Get(0), TypeId::LookupByName("ns3::UdpSocketFactory"));
    Ptr<GbnSenderApp> senderApp = CreateObject<GbnSenderApp>();
    senderApp->Setup(sendSocket, InetSocketAddress(interfaces.GetAddress(1), port), 50, 4);
    nodes.Get(0)->AddApplication(senderApp);
    senderApp->SetStartTime(Seconds(1.0));
    senderApp->SetStopTime(Seconds(20.0));

    Simulator::Run();
    Simulator::Destroy();
    return 0;
}

//ye 1 ka second part hai