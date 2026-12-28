#pragma once
#include <initializer_list>
#define ARDUINOJSON_ENABLE_PROGMEM 0
#include <ArduinoJson.h>
#include <string.h>
#include "linear_units.h"
#include "lineal_length.h"
#include "drill_task.h"

namespace V1 {
enum class Command : uint8_t {
    None,
    Configure,
    Startup,
    Load,
    Find,
    Position,
    Move,
    Jog,
    JogStop,
    Spindle,
    PneumaticTest,
    Indicator,
    Drill,
    Pause,
    Resume,
    Cancel,
    Eject,
    Acknowledge,
    ConfigBegin,
    ConfigSet,
    ConfigCommit,
    ConfigAbort,
    ConfigStatus
};

struct Schema {
    const char *name, *required, *optional;
};
static const Schema schema[] = {
    {"", "", ""},
    {"configure", "revision", "lengthToleranceMm spindleIdleMs"},
    {"startup", "", ""},
    {"loadAndMeasure", "profile leadingAngleDeg trailingAngleDeg", "expectedLengthMm"},
    {"findEnd", "end", ""},
    {"getPosition", "", ""},
    {"move", "axis", "positionMm deltaMm speedMmPerSec loadId tool"},
    {"jogStart", "axis velocityMmPerSec", "spindleTest"},
    {"jogStop", "", ""},
    {"spindle", "tool rpm", "direction"},
    {"pneumaticTest", "output on", ""},
    {"indicator", "", "red yellow green beepMs"},
    {"drill", "loadId expectedLengthMm tool xMm yMm zStartMm zStopMm spindleRpm feedMmPerSec", ""},
    {"pause", "", ""},
    {"resume", "", ""},
    {"cancel", "", ""},
    {"eject", "loadId", ""},
    {"acknowledge", "", ""},
    {"configBegin", "revision schemaVersion layoutCount pressurePointCount", ""},
    {"configSet", "revision seq section", ""},
    {"configCommit", "revision", ""},
    {"configAbort", "revision", ""},
    {"configStatus", "", ""}};
inline const char *name(Command c) { return schema[static_cast<unsigned>(c)].name; }

struct Request {
    Command command = Command::None;
    int32_t id = 0, revision = 0, loadId = 0, tolerance = 1000, idleMs = 10000;
    int32_t angleLead = 0, angleTail = 0, expected = 0, target = 0, speed = 0, beep = 0;
    LinealProfile profile = LinealProfile::Unknown;
    uint16_t onMs = 0, offMs = 0, pulseCount = 0;
    uint8_t channel = 0;
    bool outputOn = false, stopPulse = false, spindleTest = false;
    uint8_t axis = 0, lamps = 0, changed = 0;
    bool relative = false, leading = false, ccw = false;
    DrillRequest hole{};
    JsonDocument payload; // owns the decoded fields through synchronous dispatch
};

// ArduinoJson merges duplicate keys and accepts some non-JSON numbers.
// Scan the flat v1 grammar before decoding, then compare decoded member count.
class Syntax {
    const char *p, *end;
    void spaces() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\r'))
            ++p;
    }
    bool eat(char c) {
        if (p == end || *p != c) return false;
        ++p;
        return true;
    }
    bool digits() {
        const char *first = p;
        while (p < end && *p >= '0' && *p <= '9')
            ++p;
        return p != first;
    }
    bool stringToken() {
        if (!eat('"')) return false;
        while (p < end) {
            if (eat('"')) return true;
            if (eat('\\')) {
                if (p == end) return false;
                if (eat('u')) {
                    // Reject NUL and surrogate escapes. No v1 keyword contains
                    // either, and silently dropping a code unit could change a command.
                    if (end - p < 4 || !memcmp(p, "0000", 4) ||
                        ((*p == 'D' || *p == 'd') && strchr("89ABCDEFabcdef", p[1])))
                        return false;
                    for (int i = 0; i < 4; ++i)
                        if (!strchr("0123456789abcdefABCDEF", *p++)) return false;
                } else if (!strchr("\"\\/bfnrt", *p++))
                    return false;
            } else if (static_cast<unsigned char>(*p++) < 32)
                return false;
        }
        return false;
    }
    bool scalar() {
        if (p == end) return false;
        if (*p == '"') return stringToken();
        for (const char *word : {"true", "false", "null"}) {
            size_t n = strlen(word);
            if (size_t(end - p) >= n && !memcmp(p, word, n)) {
                p += n;
                return true;
            }
        }
        eat('-');
        if (!eat('0') && !digits()) return false;
        if (eat('.') && !digits()) return false;
        if (eat('e') || eat('E')) {
            if (!eat('-')) eat('+');
            if (!digits()) return false;
        }
        return true;
    }

public:
    bool parse(const char *data, size_t n, JsonDocument &doc) {
        p = data;
        end = p + n;
        if (memchr(data, 0, n)) return false;
        spaces();
        if (!eat('{')) return false;
        spaces();
        size_t count = 0;
        if (!eat('}')) {
            do {
                spaces();
                if (!stringToken()) return false;
                spaces();
                if (!eat(':')) return false;
                spaces();
                if (!scalar()) return false;
                ++count;
                spaces();
            } while (eat(','));
            if (!eat('}')) return false;
        }
        spaces();
        if (p != end || deserializeJson(doc, data, n, DeserializationOption::NestingLimit(1)) ||
            doc.overflowed() || count != doc.size())
            return false;
        for (JsonPairConst kv : doc.as<JsonObjectConst>())
            if (kv.value().is<double>() && !isfinite(kv.value().as<double>())) return false;
        return true;
    }
};

inline bool includes(const char *fields, const char *key) {
    const size_t len = strlen(key);
    while (*fields) {
        const size_t n = strcspn(fields, " ");
        if (n == len && !memcmp(key, fields, n)) return true;
        fields += n;
        if (*fields) ++fields;
    }
    return false;
}
inline bool has(JsonObjectConst q, const char *key) { return !q[key].isUnbound(); }

// Validate before any output, ownership change or motion. Only integer
// micrometres and millidegrees cross into the cooperative control tasks.
inline const char *decode(const char *data, size_t size, int32_t &lastId, Request &r) {
    JsonDocument &doc = r.payload;
    if (!Syntax().parse(data, size, doc)) return "INVALID_JSON";
    JsonObjectConst q = doc.as<JsonObjectConst>();
    if (!q["id"].is<int32_t>() || q["id"].as<int32_t>() <= 0) return "INVALID_ID";
    r.id = q["id"];
    if (r.id <= lastId) return "INVALID_ID";
    lastId = r.id;
    if (!q["v"].is<int>() || q["v"].as<int>() != 1) return "UNSUPPORTED_VERSION";
    for (unsigned i = 1; i < sizeof(schema) / sizeof(schema[0]); ++i)
        if (q["cmd"] == schema[i].name) r.command = static_cast<Command>(i);
    if (r.command == Command::None) return "UNKNOWN_COMMAND";
    if (r.command >= Command::ConfigBegin && r.command <= Command::ConfigAbort) {
        if (!q["revision"].is<int32_t>()) return "INVALID_FIELDS";
        r.revision = q["revision"];
        if (r.revision <= 0) return "OUT_OF_RANGE";
        // The transaction reader checks every record-specific key and type.
        if (r.command == Command::ConfigBegin || r.command == Command::ConfigSet) return nullptr;
    }
    // Pulse forms have disjoint key sets. Validate the entire request
    // before dispatch, including integer types (no booleans or fractions).
    if (r.command == Command::Indicator && (has(q, "pulse") || has(q, "stopPulse"))) {
        r.stopPulse = has(q, "stopPulse");
        JsonVariantConst selector = q[r.stopPulse ? "stopPulse" : "pulse"];
        if (q.size() != (r.stopPulse ? 4u : 7u) || !selector.is<const char *>()) return "INVALID_FIELDS";
        for (const char *key : {"red", "yellow", "green", "buzzer"}) {
            if (selector == key) break;
            ++r.channel;
        }
        if (r.channel >= 4) return "INVALID_FIELDS";
        if (r.stopPulse) return nullptr;
        for (const char *key : {"onMs", "offMs", "count"}) {
            if (!q[key].is<int64_t>() && !q[key].is<uint64_t>()) return "INVALID_FIELDS";
        }
        if (q["onMs"] < 1 || q["onMs"] > 60000 || q["offMs"] < 1 || q["offMs"] > 60000 ||
            q["count"] < 0 || q["count"] > 65535) return "OUT_OF_RANGE";
        r.onMs = q["onMs"];
        r.offMs = q["offMs"];
        r.pulseCount = q["count"];
        return nullptr;
    }
    const Schema &spec = schema[static_cast<unsigned>(r.command)];
    size_t missing = *spec.required ? 1 : 0;
    for (const char *s = spec.required; *s; ++s)
        if (*s == ' ') ++missing;
    const char *bad = "INVALID_FIELDS", *range = "OUT_OF_RANGE";
    for (JsonPairConst item : q) {
        const char *k = item.key().c_str();
        if (includes("v id cmd", k)) continue;
        if (includes(spec.required, k))
            --missing;
        else if (!includes(spec.optional, k))
            return bad;
        JsonVariantConst value = item.value();
        if (includes("profile end axis direction", k)) {
            if (!value.is<const char *>()) return bad;
        } else if (includes("red yellow green spindleTest on", k)) {
            if (!value.is<bool>()) return bad;
        } else if (includes("tool rpm spindleRpm revision loadId spindleIdleMs beepMs", k)) {
            if (!value.is<int32_t>()) return value.is<int64_t>() ? range : bad;
            if (value.as<int32_t>() < (!strcmp(k, "rpm") ? 0 : 1)) return range;
        } else if (!value.is<double>() || value.is<bool>())
            return bad;
    }
    if (missing) return bad;
    if (has(q, "loadId")) r.loadId = q["loadId"];
    if (has(q, "tool")) {
        if (q["tool"].as<int>() > 3) return range;
        r.hole.tool = q["tool"];
    }
    if (has(q, "axis")) {
        const char *a = q["axis"];
        if (!*a || a[1] || !strchr("xyzXYZ", *a)) return bad;
        r.axis = (*a | 32) - 'x';
    }
    auto scaled = [&](const char *key, int32_t &dest) {
        return LinearUnits::mmToUm(q[key].as<double>(), dest);
    };
    switch (r.command) {
    case Command::Configure:
        r.revision = q["revision"];
        if (has(q, "lengthToleranceMm") && (q["lengthToleranceMm"] < 0 || q["lengthToleranceMm"] > 100 ||
                                            !scaled("lengthToleranceMm", r.tolerance)))
            return range;
        if (has(q, "spindleIdleMs")) r.idleMs = q["spindleIdleMs"];
        if (r.idleMs > 600000) return range;
        break;
    case Command::PneumaticTest:
        if (!q["output"].is<int32_t>()) return bad;
        if (q["output"] < 0 || q["output"] > 9) return range;
        r.channel = q["output"];
        r.outputOn = q["on"];
        break;
    case Command::Indicator: {
        if (q.size() == 3) return bad;
        uint8_t bit = 1;
        for (const char *k : {"red", "yellow", "green"}) {
            if (has(q, k)) r.changed |= bit;
            if (q[k].as<bool>()) r.lamps |= bit;
            bit <<= 1;
        }
        if (has(q, "beepMs")) r.beep = q["beepMs"];
        if (r.beep > 10000) return range;
        break;
    }
    case Command::Load:
        if (has(q, "expectedLengthMm") &&
            (!scaled("expectedLengthMm", r.expected) || r.expected <= 0)) return range;
        if (q["profile"] == "frame")
            r.profile = LinealProfile::Frame;
        else if (q["profile"] == "mullion")
            r.profile = LinealProfile::Mullion;
        else if (q["profile"] == "sash")
            r.profile = LinealProfile::Sash;
        else if (q["profile"] == "doorSash")
            r.profile = LinealProfile::DoorSash;
        else
            return bad;
        if (!scaled("leadingAngleDeg", r.angleLead) || !scaled("trailingAngleDeg", r.angleTail) ||
            r.angleLead <= -90000 || r.angleLead >= 90000 || r.angleTail <= -90000 || r.angleTail >= 90000)
            return range;
        break;
    case Command::Find:
        r.leading = q["end"] == "leading";
        if (!r.leading && q["end"] != "trailing") return bad;
        break;
    case Command::Spindle:
        r.hole.spindleRpm = q["rpm"];
        r.ccw = q["direction"] == "ccw";
        if ((r.hole.spindleRpm || has(q, "direction")) && !r.ccw && q["direction"] != "cw") return bad;
        break;
    case Command::Move:
        r.relative = has(q, "deltaMm");
        if (r.relative == has(q, "positionMm")) return bad;
        if (has(q, "loadId") != has(q, "tool") ||
            (r.loadId && (!r.relative || !has(q, "speedMmPerSec")))) return bad;
        if (!scaled(r.relative ? "deltaMm" : "positionMm", r.target) || (r.loadId && !r.target)) return range;
        if (has(q, "speedMmPerSec") && (q["speedMmPerSec"] < 0.001 || !scaled("speedMmPerSec", r.speed)))
            return range;
        break;
    case Command::Jog:
        if (has(q, "spindleTest")) r.spindleTest = q["spindleTest"];
        if (fabs(q["velocityMmPerSec"].as<double>()) < 0.001 || !scaled("velocityMmPerSec", r.speed) ||
            r.speed == INT32_MIN)
            return range;
        break;
    case Command::Drill: {
        DrillRequest &h = r.hole;
        int32_t feed;
        if (!scaled("expectedLengthMm", r.expected) || !scaled("xMm", h.xUm) || q["xMm"] < 0 ||
            !scaled("yMm", h.yUm) || !scaled("zStartMm", h.zStartUm) || !scaled("zStopMm", h.zStopUm) ||
            h.zStartUm == h.zStopUm || q["feedMmPerSec"] < 0.001 || !scaled("feedMmPerSec", feed))
            return range;
        h.feedUmPerSecond = feed;
        h.spindleRpm = q["spindleRpm"];
        break;
    }
    default:
        break;
    }
    return nullptr;
}
} // namespace V1
