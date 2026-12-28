#pragma once
#include "firmware_version.h"
#include <initializer_list>
// ClearCore 1.7.1 has an incompatible AVR pgm_read_ptr shim.
#define ARDUINOJSON_ENABLE_PROGMEM 0
#include <ArduinoJson.h>
#include <stdint.h>
#include <string.h>

// One outstanding frame. The transport must drain it before feeding more bytes.
class BenchSession {
public:
    bool failed = false;
    char output[1280];
    size_t pending = 0;
    size_t offset = 0;
    uint32_t queuedAt = 0;

    void begin(uint32_t now, bool estop) {
        failed = false;
        used = lastId = 0;
        status(now, estop);
    }

    void tick(uint32_t now, bool estop) {
        if (!pending && (estop != previousStop || now - lastStatus >= 1000))
            status(now, estop);
    }

    bool receive(char c, uint32_t now) {
        if (c != '\n') {
            if (used == sizeof(input) - 1) return false;
            input[used++] = c;
            return true;
        }
        request(now);
        used = 0;
        return true;
    }

private:
    char input[512];
    size_t used = 0;
    int32_t lastId = 0;
    uint32_t lastStatus = 0;
    bool previousStop = false;

    void queue(JsonDocument &doc, uint32_t now) {
        offset = 0;
        queuedAt = now;
        if (doc.overflowed() || measureJson(doc) >= sizeof(output)) {
            failed = true;
            pending = 0;
            return;
        }
        pending = serializeJson(doc, output, sizeof(output));
        output[pending++] = '\n';
    }

    static void positions(JsonDocument &doc, uint32_t now) {
        doc["sampleTimeMs"] = now;
        JsonObject axes = doc["commandedMm"].to<JsonObject>();
        for (const char *name : {"x", "y", "z"}) axes[name] = nullptr;
        JsonObject stock = doc["lineal"].to<JsonObject>();
        stock["leadingXmm"] = nullptr;
        stock["trailingXmm"] = nullptr;
        stock["measuredLengthMm"] = nullptr;
    }

    void status(uint32_t now, bool estop) {
        previousStop = estop;
        lastStatus = now;
        JsonDocument doc;
        doc["v"] = 1;
        doc["type"] = "status";
        doc["source"] = "clearcore";
        doc["firmwareVersion"] = LPM_FIRMWARE_VERSION;
        doc["firmwareBuild"] = LPM_FIRMWARE_BUILD;
        doc["configSchemaVersion"] = nullptr;
        doc["readOnly"] = true;
        doc["state"] = "unconfigured";
        doc["estop"] = estop;
        for (const char *key : {"phase", "activeId", "configuredRevision", "fault",
                                "pressurePsi", "loadId", "activeTool", "direction"})
            doc[key] = nullptr;
        for (const char *key : {"homed", "recoveryRequired", "lengthRejected", "pausePending"})
            doc[key] = false;
        positions(doc, now);
        JsonArray rpm = doc["spindleRpm"].to<JsonArray>();
        JsonObject axes = doc["axes"].to<JsonObject>();
        for (const char *name : {"x", "y", "z"}) {
            rpm.add(nullptr);
            JsonObject axis = axes[name].to<JsonObject>();
            axis["positionMm"] = nullptr;
            axis["torquePct"] = nullptr;
            axis["state"] = "disabled";
        }
        JsonObject indicator = doc["indicator"].to<JsonObject>();
        for (const char *key : {"red", "yellow", "green", "buzzer"}) indicator[key] = false;
        queue(doc, now);
    }

    // Bench subset uses flat v1 requests with literal ASCII names/values.
    // Check framing and member count since ArduinoJson accepts trailing
    // content after an object and merges duplicate keys.
    bool flat(size_t fields) const {
        char previous = 0;
        bool quoted = false, started = false, ended = false;
        size_t keys = 0;
        for (size_t i = 0; i < used; ++i) {
            char c = input[i];
            if (c == ' ' || c == '\t' || c == '\r') continue;
            if (ended || c < 32 || c == '\\' || c == '\'') return false;
            if (c == '"') quoted = !quoted;
            if (quoted) continue;
            if (c == '{') {
                if (started) return false;
                started = true;
            }
            if (c == '}') ended = true;
            if (c == ':') {
                if (previous != '"') return false;
                ++keys;
            }
            previous = c;
        }
        return started && ended && keys == fields;
    }

    void request(uint32_t now) {
        JsonDocument req, reply;
        reply["v"] = 1;
        reply["id"] = nullptr;
        const char *reason = nullptr;
        if (deserializeJson(req, input, used, DeserializationOption::NestingLimit(1))
            || !flat(req.size())) {
            reason = "INVALID_JSON";
        } else if (!req["id"].is<int32_t>() || req["id"].as<int32_t>() <= 0) {
            reason = "INVALID_ID";
        } else {
            int32_t id = req["id"];
            reply["id"] = id;
            if (id <= lastId) reason = "INVALID_ID";
            else {
                lastId = id;
                if (!req["v"].is<int>() || req["v"].as<int>() != 1) reason = "UNSUPPORTED_VERSION";
                else if (!req["cmd"].is<const char *>()) reason = "UNKNOWN_COMMAND";
                else if (strcmp(req["cmd"].as<const char *>(), "getPosition") != 0) reason = "READ_ONLY";
                else if (req.size() != 3) reason = "INVALID_FIELDS";
            }
        }
        if (reason) {
            reply["result"] = "rejected";
            reply["reason"] = reason;
        } else {
            reply["result"] = "complete";
            positions(reply, now);
        }
        queue(reply, now);
    }
};
