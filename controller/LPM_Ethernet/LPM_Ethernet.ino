// Standalone passive TCP bench target. No machine runtime or output drivers.
#include <ClearCore.h>
#include <Ethernet.h>
#include "session.h"

EthernetServer listener(5000);
EthernetClient peer;
BenchSession session;
const int stopInput = CLEARCORE_PIN_IO3; // provisional NC input, see LPM/pin_definitions.h

void setup() {
    pinMode(stopInput, INPUT);
    IPAddress none(0, 0, 0, 0);
    Ethernet.begin(nullptr, IPAddress(192, 168, 50, 20), none, none,
                   IPAddress(255, 255, 255, 0));
    listener.begin();
}

void loop() {
    Ethernet.maintain();
    if (peer && (!peer.connected() || Ethernet.linkStatus() == LinkOFF)) peer.stop();
    EthernetClient incoming = listener.accept();
    uint32_t now = millis();
    bool estop = !digitalRead(stopInput);
    if (incoming) {
        if (peer) {
            incoming.print("{\"v\":1,\"id\":null,\"result\":\"rejected\",\"reason\":\"BUSY\"}\n");
            incoming.stop();
        } else {
            peer = incoming;
            session.begin(now, estop);
        }
    }
    if (!peer) return;
    session.tick(now, estop);
    if (!session.pending && !session.failed) {
        int count = peer.available();
        for (int i = 0; i < count && i < 64 && !session.pending; ++i) {
            int c = peer.read();
            if (c < 0) break;
            if (!session.receive(char(c), now) || session.failed) {
                peer.stop();
                return;
            }
        }
    }
    if (session.failed) {
        peer.stop();
        return;
    }
    if (!session.pending) return;
    if (now - session.queuedAt >= 2000) {
        peer.stop();
        return;
    }
    size_t sent = peer.write((const uint8_t *)session.output + session.offset, session.pending);
    // The wrapper can return zero after tcp_write queued bytes if
    // tcp_output failed. Retrying that frame could duplicate it.
    if (!sent) {
        peer.stop();
        return;
    }
    session.offset += sent;
    session.pending -= sent;
}
