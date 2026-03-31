#include "ns3/applications-module.h"
#include "ns3/core-module.h"
#include "ns3/internet-module.h"
#include "ns3/network-module.h"
#include "ns3/point-to-point-module.h"
#include "ns3/error-model.h"
#include "ns3/random-variable-stream.h"

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("ABP");

// ----------------- ABP Header -----------------------
struct AbpHeader
{
    uint8_t seqnum;
    uint8_t acknum;
    uint8_t isNak;     // 0 = ACK, 1 = NAK
    uint16_t checksum;

    AbpHeader(uint8_t s = 0, uint8_t a = 0, uint8_t n = 0)
        : seqnum(s), acknum(a), isNak(n)
    {
        checksum = seqnum + acknum + isNak;
    }
};

// ---------------- Sender Application -----------------
class SenderApp : public Application
{
public:
    SenderApp();
    virtual ~SenderApp();
    void Setup(Ptr<Socket> socket, Address peer, uint32_t totalPackets);

private:
    virtual void StartApplication(void);
    virtual void StopApplication(void);
    void SendPacket(void);
    void PacketReceived(Ptr<Socket> socket);
    void Timeout(void);

    Ptr<Socket> m_socket;
    Address m_peer;
    uint32_t m_totalPackets;
    uint32_t m_sentPackets;
    EventId m_timeoutEvent;
    bool m_waitingAck;
    bool m_lastPacketAcked;
    uint8_t m_seqNum;
    uint32_t m_retransmissions;
};

SenderApp::SenderApp()
    : m_socket(0), m_totalPackets(0), m_sentPackets(0),
      m_waitingAck(false), m_lastPacketAcked(false),
      m_seqNum(0), m_retransmissions(0) {}

SenderApp::~SenderApp() { m_socket = 0; }

void SenderApp::Setup(Ptr<Socket> socket, Address peer, uint32_t totalPackets)
{
    m_socket = socket;
    m_peer = peer;
    m_totalPackets = totalPackets;
}

void SenderApp::StartApplication()
{
    m_socket->Bind();
    m_socket->Connect(m_peer);
    m_socket->SetRecvCallback(MakeCallback(&SenderApp::PacketReceived, this));
    Simulator::Schedule(Seconds(0.0), &SenderApp::SendPacket, this);
}

void SenderApp::StopApplication()
{
    if (m_socket) m_socket->Close();
    Simulator::Cancel(m_timeoutEvent);
    NS_LOG_UNCOND("Sender: Total retransmissions ==> " << m_retransmissions);
}

void SenderApp::SendPacket()
{
    if (m_sentPackets < m_totalPackets && !m_waitingAck)
    {
        AbpHeader hdr(m_seqNum, 0, 0);
        Ptr<Packet> packet = Create<Packet>((uint8_t *)&hdr, sizeof(hdr));
        m_socket->Send(packet);

        NS_LOG_UNCOND("Sender: Sent packet Seq==>" << (int)m_seqNum
                        << " at " << Simulator::Now().GetSeconds() << "s");

        m_waitingAck = true;
        m_lastPacketAcked = false;
        if (m_timeoutEvent.IsPending())
            Simulator::Cancel(m_timeoutEvent);

        m_timeoutEvent = Simulator::Schedule(Seconds(2.0), &SenderApp::Timeout, this);
    }
}

void SenderApp::PacketReceived(Ptr<Socket> socket)
{
    Ptr<Packet> packet = socket->Recv();
    AbpHeader hdr;
    packet->CopyData((uint8_t *)&hdr, sizeof(hdr));

    if (hdr.isNak)
    {
        if (hdr.acknum != m_seqNum)
        {
            NS_LOG_UNCOND("Sender: Ignored stale NAK for Seq=" << (int)hdr.acknum);
            return;
        }

        NS_LOG_UNCOND("Sender: Received NAK for Seq==>" << (int)hdr.acknum
                        << " at " << Simulator::Now().GetSeconds() << "s. Retransmitting...");
        m_waitingAck = false;
        m_retransmissions++;
        SendPacket();
        return;
    }

    if (hdr.acknum == m_seqNum)
    {
        Simulator::Cancel(m_timeoutEvent);
        m_sentPackets++;
        m_seqNum = 1 - m_seqNum;
        m_waitingAck = false;
        m_lastPacketAcked = true;
	NS_LOG_UNCOND("Sender: Received ACK for Seq==>" << (int)hdr.acknum
                        << " at " << Simulator::Now().GetSeconds());
        if (m_sentPackets < m_totalPackets)
            Simulator::Schedule(Seconds(0.0), &SenderApp::SendPacket, this);
        else
            NS_LOG_UNCOND("Sender: All packets sent successfully.");
    }
}

void SenderApp::Timeout()
{
    if (m_lastPacketAcked) return; // Already acknowledged, ignore timeout

    NS_LOG_UNCOND("Sender: Timeout for Seq==>" << (int)m_seqNum
                    << " at " << Simulator::Now().GetSeconds() << "s. Retransmitting...");
    m_waitingAck = false;
    m_retransmissions++;
    SendPacket();
}

// ---------------- Receiver Application -----------------
class ReceiverApp : public Application
{
public:
    ReceiverApp();
    virtual ~ReceiverApp();
    void Setup(Ptr<Socket> socket, Ptr<RateErrorModel> em);

private:
    virtual void StartApplication(void);
    virtual void StopApplication(void);
    void HandleRead(Ptr<Socket> socket);

    Ptr<Socket> m_socket;
    uint8_t m_expectedSeq;
    Ptr<RateErrorModel> m_errorModel;
    bool m_duplicateNakSent;
};

ReceiverApp::ReceiverApp() : m_socket(0), m_expectedSeq(0), m_duplicateNakSent(false) {}
ReceiverApp::~ReceiverApp() { m_socket = 0; }

void ReceiverApp::Setup(Ptr<Socket> socket, Ptr<RateErrorModel> em)
{
    m_socket = socket;
    m_errorModel = em;
}

void ReceiverApp::StartApplication()
{
    m_socket->Bind();
    m_socket->SetRecvCallback(MakeCallback(&ReceiverApp::HandleRead, this));
}

void ReceiverApp::StopApplication()
{
    if (m_socket) m_socket->Close();
}

void ReceiverApp::HandleRead(Ptr<Socket> socket)
{
    Ptr<Packet> packet;
    Address from;

    while ((packet = socket->RecvFrom(from)))
    {
        bool corrupted = m_errorModel->IsCorrupt(packet);

        AbpHeader hdr;
        packet->CopyData((uint8_t *)&hdr, sizeof(hdr));

        if (corrupted)
        {
            NS_LOG_UNCOND("Receiver: Packet corrupted! Sending NAK for Seq==>" << (int)m_expectedSeq);
            AbpHeader nakHdr(0, m_expectedSeq, 1);
            Ptr<Packet> nak = Create<Packet>((uint8_t *)&nakHdr, sizeof(nakHdr));
            socket->SendTo(nak, 0, from);
            continue;
        }

        if (hdr.seqnum == m_expectedSeq)
        {
            NS_LOG_UNCOND("Receiver: Received new packet Seq==>" << (int)hdr.seqnum);
            m_expectedSeq = 1 - m_expectedSeq;

            AbpHeader ackHdr(0, hdr.seqnum, 0);
            Ptr<Packet> ack = Create<Packet>((uint8_t *)&ackHdr, sizeof(ackHdr));
            socket->SendTo(ack, 0, from);
            NS_LOG_UNCOND("Receiver: Sent ACK==>" << (int)ackHdr.acknum);
            m_duplicateNakSent = false;
        }
        else
        {
            if (!m_duplicateNakSent)
            {
                NS_LOG_UNCOND("Receiver: Duplicate/out-of-order packet Seq==>" << (int)hdr.seqnum
                                << ". Sending NAK for Seq==>" << (int)m_expectedSeq);
                AbpHeader nakHdr(0, m_expectedSeq, 1);
                Ptr<Packet> nak = Create<Packet>((uint8_t *)&nakHdr, sizeof(nakHdr));
                socket->SendTo(nak, 0, from);
                m_duplicateNakSent = true;
            }
        }
    }
}

// -------------------------- MAIN ----------------------------------
int main(int argc, char *argv[])
{
    CommandLine cmd;
    cmd.Parse(argc, argv);
	
   // RngSeedManager::SetSeed (time(NULL));   // Change global seed
   // RngSeedManager::SetRun (rand());        // Different random stream each run

	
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
    lossModel->SetAttribute("ErrorRate", DoubleValue(0.1)); // 1% packet loss
    lossModel->SetAttribute("ErrorUnit", StringValue("ERROR_UNIT_PACKET"));
    devices.Get(1)->SetAttribute("ReceiveErrorModel", PointerValue(lossModel));

    // ------------------ Corruption Model ----------------------
    Ptr<RateErrorModel> corruptionModel = CreateObject<RateErrorModel>();
    Ptr<UniformRandomVariable> uv = CreateObject<UniformRandomVariable>();
    corruptionModel->SetRandomVariable(uv);
    corruptionModel->SetRate(0.01); // 1% corruption

    // ------------------ Receiver ----------------------
    Ptr<Socket> recvSocket = Socket::CreateSocket(nodes.Get(1), TypeId::LookupByName("ns3::UdpSocketFactory"));
    InetSocketAddress local = InetSocketAddress(Ipv4Address::GetAny(), port);
    recvSocket->Bind(local);

    Ptr<ReceiverApp> receiverApp = CreateObject<ReceiverApp>();
    receiverApp->Setup(recvSocket, corruptionModel);
    nodes.Get(1)->AddApplication(receiverApp);
    receiverApp->SetStartTime(Seconds(0.0));
    receiverApp->SetStopTime(Seconds(20.0));

    // ------------------ Sender ----------------------
    Ptr<Socket> sendSocket = Socket::CreateSocket(nodes.Get(0), TypeId::LookupByName("ns3::UdpSocketFactory"));
    Ptr<SenderApp> senderApp = CreateObject<SenderApp>();
    senderApp->Setup(sendSocket, InetSocketAddress(interfaces.GetAddress(1), port), 10); // 10 packets
    nodes.Get(0)->AddApplication(senderApp);
    senderApp->SetStartTime(Seconds(1.0));
    senderApp->SetStopTime(Seconds(20.0));

    Simulator::Run();
    Simulator::Destroy();
    return 0;
}