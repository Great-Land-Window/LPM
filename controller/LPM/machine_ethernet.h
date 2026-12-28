#pragma once
#include <Ethernet.h>
#include "machine_session.h"

// ClearCore Arduino 1.7.1. Keep the wrapper server, connection ownership
// and reads. Its write() busy-waits up to 5 ms after enqueueing. Use the
// exposed connection state to make just one non-waiting lwIP enqueue.
class HmiPeer : public EthernetClient {
public:
    HmiPeer() = default;
    explicit HmiPeer(const EthernetClient &socket) : EthernetClient(socket) {}
    bool live() { return m_tcpClient.Connected(); }
    bool progress(uint32_t now) {
        if (!live()) return false;
        auto *state = m_tcpClient.ConnectionState();
        auto *pcb = state->pcb;
        // The wrapper reserves one byte in its ring but its packet length
        // check includes that slot. Discard a saturated session before parsing.
        if ((state->dataTail + 1) % TCP_DATA_BUFFER_SIZE == state->dataHead ||
            (pcb->refused_data && pcb->refused_data->tot_len >= TCP_DATA_BUFFER_SIZE))
            return false;
        if (!pcb->unacked && !pcb->unsent) watching_ = false;
        if (!watching_ || ack_ != pcb->lastack) {
            ack_ = pcb->lastack;
            since_ = now;
            watching_ = pcb->unacked || pcb->unsent;
        }
        return !watching_ || now - since_ < 3000;
    }
    int sendSome(const uint8_t *data, size_t count) {
        if (!live()) return -1;
        auto *pcb = m_tcpClient.ConnectionState()->pcb;
        if (count > 512) count = 512;
        if (count > tcp_sndbuf(pcb)) count = tcp_sndbuf(pcb);
        if (!count) return 0;
        err_t result = tcp_write(pcb, data, count, TCP_WRITE_FLAG_COPY);
        if (result == ERR_MEM) return 0;
        // Do not retry a frame after an ambiguous output failure.
        if (result != ERR_OK || tcp_output(pcb) != ERR_OK) return -1;
        return int(count);
    }

private:
    bool watching_ = false;
    uint32_t since_ = 0, ack_ = 0;
};

class MachineEthernet {
    EthernetServer server{5000};
    HmiPeer peer;
    MachineSession session;
    uint8_t input[64]{};
    int index = 0, count = 0;
    bool sessionOpen = false;
    void drop() {
        session.disconnect();
        sessionOpen = false;
        if (peer) peer.stop();
        index = count = 0;
    }

public:
    explicit MachineEthernet(ClearCoreRuntime &runtime, CalibrationReview review = nullptr, TouchReview step = nullptr)
        : session(runtime, review, step) {}
    void begin() {
        IPAddress none(0, 0, 0, 0);
        Ethernet.begin(nullptr, IPAddress(192, 168, 50, 20), none, none, IPAddress(255, 255, 255, 0));
        server.begin();
    }
    void service(uint32_t now) {
        session.tick(now);
        // ClearCore 1.7.1 accept() refreshes lwIP even without a new client.
        HmiPeer incoming(server.accept());
        // The wrapper may already have discarded its connection state.
        // End the old lease and discard partial requests before admitting a new peer.
        if (sessionOpen && !peer) drop();
        const bool occupied = peer;
        const bool linkDown = Ethernet.linkStatus() == LinkOFF;
        if (occupied && (linkDown || !peer.progress(now) || session.stalled(now))) drop();
        if (incoming) {
            if (occupied || linkDown) {
                static const char busy[] =
                    "{\"v\":1,\"id\":null,\"result\":\"rejected\",\"reason\":\"BUSY\"}\n";
                incoming.sendSome(reinterpret_cast<const uint8_t *>(busy), sizeof busy - 1);
                incoming.stop();
            } else {
                peer = incoming;
                sessionOpen = true;
                session.begin(now);
            }
        }
        if (!peer) return;
        if (!session.pending()) {
            if (index == count) {
                index = 0;
                count = peer.read(input, sizeof input);
                if (count < 0) return drop();
            }
            while (index < count && !session.pending())
                if (!session.receive(char(input[index++]), now)) return drop();
        }
        if (session.stalled(now)) return drop();
        if (session.pending()) {
            const int sent = peer.sendSome(session.bytes(), session.pending());
            if (sent < 0) return drop();
            session.consume(sent);
        }
    }
};
