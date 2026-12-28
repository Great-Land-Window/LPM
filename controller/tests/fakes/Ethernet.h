#pragma once
#include <cstdint>
#include <cstring>
#include <string>

// Deterministic substitute for the small subset used by machine_ethernet.h.
enum { TCP_DATA_BUFFER_SIZE = 600, LinkOFF, LinkON, TCP_WRITE_FLAG_COPY, ERR_OK, ERR_MEM };
using err_t = int;
struct IPAddress {
    IPAddress(int, int, int, int) {}
};
struct FakeSocket {
    FakeSocket *pcb = this;
    struct Packet {
        size_t tot_len;
    };
    Packet *refused_data = nullptr;
    int dataHead = 0, dataTail = 0;
    std::string input, output;
    uint32_t lastack = 0;
    bool live = true, unacked = false, unsent = false;
    size_t capacity = 512;
    bool noMemory = false, lostState = false;
};
static size_t tcp_sndbuf(FakeSocket *s) { return s->capacity; }
static err_t tcp_write(FakeSocket *s, const uint8_t *bytes, size_t n, int) {
    assert(n <= 512 && n <= s->capacity);
    if (s->noMemory) return ERR_MEM;
    s->output.append(reinterpret_cast<const char *>(bytes), n);
    return ERR_OK;
}
static err_t tcp_output(FakeSocket *) { return ERR_OK; }
struct EthernetClient {
    struct Client {
        FakeSocket *s = nullptr;
        bool Connected() { return s && s->live; }
        FakeSocket *ConnectionState() { return s; }
    } m_tcpClient;
    explicit EthernetClient(FakeSocket *s = nullptr) { m_tcpClient.s = s; }
    operator bool() { return m_tcpClient.s && !m_tcpClient.s->lostState; }
    void stop() {
        m_tcpClient.s->live = false;
        m_tcpClient.s = nullptr;
    }
    int read(uint8_t *p, size_t size) {
        auto &input = m_tcpClient.s->input;
        size_t n = size < input.size() ? size : input.size();
        memcpy(p, input.data(), n);
        input.erase(0, n);
        return int(n);
    }
};
static FakeSocket *incomingSocket = nullptr;
struct EthernetServer {
    explicit EthernetServer(int port) { assert(port == 5000); }
    void begin() {}
    EthernetClient accept() {
        EthernetClient client(incomingSocket);
        incomingSocket = nullptr;
        return client;
    }
};
static struct Network {
    int link = LinkON;
    void maintain() {}
    void begin(void *, IPAddress, IPAddress, IPAddress, IPAddress) {}
    int linkStatus() { return link; }
} Ethernet;
