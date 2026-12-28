// Separate from *_test.cpp because this target also needs ArduinoJson 7.
#include "../LPM_Ethernet/session.h"
#include <cassert>
#include <string>
#include <iostream>

BenchSession session;

JsonDocument drain() {
    assert(session.pending && session.output[session.pending - 1] == '\n');
    JsonDocument doc;
    assert(!deserializeJson(doc, session.output, session.pending));
    std::cout.write(session.output, session.pending);
    if (doc["type"] == "status")
        assert(std::string(session.output, session.pending).find("\"configSchemaVersion\":null") != std::string::npos);
    session.pending = 0;
    return doc;
}

JsonDocument send(const std::string &line) {
    for (char c : line) {
        assert(!session.pending);
        assert(session.receive(c, 1100));
    }
    return drain();
}

int main() {
    session.begin(UINT32_MAX - 499, false);
    auto status = drain();
    assert(status["readOnly"].as<bool>() && status["source"] == "clearcore");
    assert(status["firmwareVersion"] == LPM_FIRMWARE_VERSION);
    assert(status["firmwareBuild"] == LPM_FIRMWARE_BUILD);
    assert(status["axes"].size() == 3 && status["pressurePsi"].isNull());
    session.tick(499, false);
    assert(!session.pending);
    session.tick(500, false);
    assert(drain()["sampleTimeMs"] == 500);
    session.tick(501, true);
    assert(drain()["estop"].as<bool>());

    std::string poll = "{\"cmd\": \"getPosition\", \"id\": 1, \"v\": 1}\r\n";
    auto reply = send(std::string(512 - poll.size(), ' ') + poll);
    assert(reply["id"] == 1 && reply["result"] == "complete");
    assert(reply["commandedMm"].size() == 3 && reply["lineal"].size() == 3);
    assert(send(poll)["reason"] == "INVALID_ID");
    assert(send("{\"v\":1,\"id\":2,\"cmd\":\"startup\"}\n")["reason"] == "READ_ONLY");
    assert(send("{\"v\":2,\"id\":3,\"cmd\":\"getPosition\"}\n")["reason"] == "UNSUPPORTED_VERSION");
    assert(send("{\"v\":1,\"id\":4,\"id\":5,\"cmd\":\"getPosition\"}\n")["reason"] == "INVALID_JSON");
    assert(send("{\"v\":1,\"id\":4,\"cmd\":\"getPosition\"}{}\n")["reason"] == "INVALID_JSON");
    assert(send("{\"v\":1,\"id\":true,\"cmd\":\"getPosition\"}\n")["reason"] == "INVALID_ID");
    for (int i = 0; i < 511; ++i) assert(session.receive(' ', 0));
    assert(!session.receive(' ', 0));
    session.begin(1010, false);
    drain();
    assert(send(poll)["result"] == "complete");
}
