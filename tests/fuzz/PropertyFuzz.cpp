// Deterministic property-based fuzzer for CyKive.
//
// Generates random documents covering every supported field category, then checks:
//   P1  typed binary round trip is exact (with and without embedded schema)
//   P2  typed JSON round trip is exact
//   P3  delta(a -> b) applied to a yields b
//   P4  dynamic binary -> JSON -> binary is lossless
//   P5  mutated binary never crashes; when accepted (typed or dynamic) re-encoding is stable
//   P6  mutated JSON never crashes; when accepted re-encoding is stable
//   P7  mutated deltas never crash
//
// Usage: cykive_property_fuzz [iterations=2000] [seed=0x1234567]
//        cykive_property_fuzz --seeds <dir> [count=64]   (writes a libFuzzer seed corpus)
// Build with CYKIVE_SANITIZE_ADDRESS=ON to catch memory errors. Exit code 1 on any failure.
#include "cykive/CyKive.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include "FuzzTypes.h"

namespace fz {

using namespace cykive;

struct Rng {
    uint64_t s;
    uint64_t next() {
        uint64_t z = (s += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
    size_t index(size_t bound) { return bound != 0 ? static_cast<size_t>(next() % bound) : 0; }
    uint8_t byte() { return static_cast<uint8_t>(next() & 0xFFU); }
};

std::string randomString(Rng& r) {
    std::string s;
    const size_t len = r.index(6);
    for (size_t i = 0; i < len; ++i) {
        switch (r.next() % 10) {
            case 0: s += "\xC3\xA9"; break; // multi-byte UTF-8
            case 1: s += '"'; break;
            case 2: s += '\\'; break;
            case 3: s += static_cast<char>(r.index(32)); break; // control characters
            default: s += static_cast<char>('a' + static_cast<int>(r.index(26))); break;
        }
    }
    return s;
}

double randomDouble(Rng& r) {
    switch (r.next() % 6) {
        case 0: return 0.1;
        case 1: return -0.0;
        case 2: return 1e308;
        case 3: return 5e-324;
        case 4: return static_cast<double>(static_cast<int64_t>(r.next())) / 3.0;
        default: return 1.0 / 3.0;
    }
}

float randomFloat(Rng& r) {
    switch (r.next() % 4) {
        case 0: return 0.25f;
        case 1: return -0.0f;
        case 2: return 3.0e38f;
        default: return static_cast<float>(static_cast<int32_t>(r.next() & 0xFFFFFU)) / 7.0f;
    }
}

Leaf randomLeaf(Rng& r) {
    return Leaf{static_cast<int32_t>(r.next()), randomDouble(r), randomString(r)};
}

Doc randomDoc(Rng& r) {
    Doc d;
    d.id = r.next() % 3 == 0 ? ~0ULL : r.next();
    d.small = static_cast<int8_t>(r.byte());
    d.title = randomString(r);
    for (size_t i = r.index(4); i != 0; --i) d.weights.push_back(randomFloat(r));
    for (size_t i = r.index(3); i != 0; --i) d.leaves.push_back(randomLeaf(r));
    for (size_t i = r.index(4); i != 0; --i) d.counters[randomString(r)] = static_cast<int64_t>(r.next());
    if ((r.next() & 1U) != 0) d.extra = randomLeaf(r);
    for (size_t i = r.index(5); i != 0; --i) d.blob.push_back(r.byte());
    switch (r.next() % 4) {
        case 1: d.var = static_cast<int32_t>(r.next()); break;
        case 2: d.var = randomString(r); break;
        case 3: d.var = randomLeaf(r); break;
        default: break;
    }
    if ((r.next() & 1U) != 0) d.ptr = std::make_unique<Leaf>(randomLeaf(r));
    for (size_t i = r.index(3); i != 0; --i) {
        std::vector<int16_t> v;
        for (size_t j = r.index(3); j != 0; --j) v.push_back(static_cast<int16_t>(r.next() & 0xFFFFU));
        d.nested.push_back(v);
    }
    for (auto& a : d.arr) a = static_cast<uint32_t>(r.next());
    d.kind = (r.next() & 1U) != 0 ? Kind::C : Kind::B;
    switch (r.next() % 3) {
        case 1: d.oo = std::optional<int32_t>{}; break;
        case 2: d.oo = std::optional<int32_t>{static_cast<int32_t>(r.next())}; break;
        default: break;
    }
    for (size_t i = r.index(3); i != 0; --i) {
        auto& v = d.mv[static_cast<int32_t>(r.next() % 100) - 50];
        for (size_t j = r.index(3); j != 0; --j) v.push_back(randomString(r));
    }
    return d;
}

const char* firstDifference(const Doc& a, const Doc& b) {
    if (a.id != b.id) return "id";
    if (a.small != b.small) return "small";
    if (a.title != b.title) return "title";
    if (a.weights.size() != b.weights.size()) return "weights";
    for (size_t i = 0; i < a.weights.size(); ++i) {
        if (!sameFloat(a.weights[i], b.weights[i])) return "weights";
    }
    if (!(a.leaves == b.leaves)) return "leaves";
    if (a.counters != b.counters) return "counters";
    if (!(a.extra == b.extra)) return "extra";
    if (a.blob != b.blob) return "blob";
    if (!(a.var == b.var)) return "var";
    if ((a.ptr == nullptr) != (b.ptr == nullptr) || (a.ptr && !(*a.ptr == *b.ptr))) return "ptr";
    if (a.nested != b.nested) return "nested";
    if (a.arr != b.arr) return "arr";
    if (a.kind != b.kind) return "kind";
    if (a.oo != b.oo) return "oo";
    if (a.mv != b.mv) return "mv";
    return nullptr;
}

void mutate(Rng& r, std::vector<uint8_t>& m) {
    static constexpr uint8_t kInteresting[] = {0, 0xFF, 0x7F, 0x80, 0x01, 0xFE};
    const int ops = 1 + static_cast<int>(r.index(4));
    for (int o = 0; o < ops && !m.empty(); ++o) {
        switch (r.next() % 6) {
            case 0: m[r.index(m.size())] ^= static_cast<uint8_t>(1U << (r.next() & 7U)); break;
            case 1: m[r.index(m.size())] = kInteresting[r.index(sizeof kInteresting)]; break;
            case 2: m.insert(m.begin() + static_cast<std::ptrdiff_t>(r.index(m.size() + 1)), r.byte()); break;
            case 3: m.erase(m.begin() + static_cast<std::ptrdiff_t>(r.index(m.size()))); break;
            case 4: m.resize(r.index(m.size() + 1)); break;
            default: {
                const size_t at = r.index(m.size());
                const size_t len = r.index(8);
                for (size_t i = 0; i < len && at + i < m.size(); ++i) m[at + i] = 0xFF;
                break;
            }
        }
    }
}

class Report {
public:
    void fail(const std::string& property, int iteration, const std::string& detail) {
        ++failures_;
        if (seen_.insert(property + detail.substr(0, 40)).second) {
            std::printf("[%s] iteration %d: %.300s\n", property.c_str(), iteration, detail.c_str());
        }
    }
    [[nodiscard]] int failures() const { return failures_; }

private:
    int failures_ = 0;
    std::set<std::string> seen_;
};

int run(int iterations, uint64_t seed) {
    Rng r{seed};
    Report report;
    ReadOptions mutatedRead;
    mutatedRead.limits.verifyChecksum = false;
    mutatedRead.limits.maxTotalAllocationBytes = 8ULL << 20;
    mutatedRead.limits.maxSequenceElements = 100000;
    mutatedRead.limits.maxStringBytes = 1U << 20;
    WriteOptions embedded;
    embedded.embedSchema = true;

    long typedAccepted = 0, dynamicAccepted = 0, jsonAccepted = 0;
    for (int it = 0; it < iterations; ++it) {
        const Doc a = randomDoc(r);
        const Doc b = randomDoc(r);

        // P1
        auto bin = BinaryWriter::writeDocument(a, (it & 1) != 0 ? embedded : WriteOptions{});
        if (!bin) {
            report.fail("P1 write", it, bin.status().toString());
            continue;
        }
        auto back = BinaryReader::readDocument<Doc>(bin.value());
        if (!back) {
            report.fail("P1 read", it, back.status().toString());
        } else if (const char* d = firstDifference(a, back.value())) {
            report.fail("P1 mismatch", it, d);
        }

        // P2
        auto js = JsonWriter::writeToString(a);
        if (!js) {
            report.fail("P2 write", it, js.status().toString());
        } else {
            auto jb = JsonReader::readFromString<Doc>(js.value());
            if (!jb) {
                report.fail("P2 read", it, jb.status().toString());
            } else if (const char* d = firstDifference(a, jb.value())) {
                report.fail("P2 mismatch", it, d);
            }
        }

        // P3
        auto delta = DeltaCodec::encodeDelta(a, b);
        if (!delta) {
            report.fail("P3 encode", it, delta.status().toString());
        } else {
            Doc target = BinaryReader::readDocument<Doc>(BinaryWriter::writeDocument(a).value()).value();
            Status st = DeltaCodec::applyDeltaBytes(target, delta.value());
            if (!st) {
                report.fail("P3 apply", it, st.toString());
            } else if (const char* d = firstDifference(target, b)) {
                report.fail("P3 mismatch", it, d);
            }
        }

        // P4
        const std::vector<uint8_t> withSchema = BinaryWriter::writeDocument(a, embedded).value();
        auto dynJson = convertDynamicBinaryToJson(withSchema);
        if (!dynJson) {
            report.fail("P4 to-json", it, dynJson.status().toString());
        } else {
            auto rebuilt = convertDynamicJsonToBinary(dynJson.value());
            if (!rebuilt) {
                report.fail("P4 to-bin", it, rebuilt.status().toString());
            } else {
                auto typed = BinaryReader::readDocument<Doc>(rebuilt.value());
                if (!typed) {
                    report.fail("P4 typed read", it, typed.status().toString());
                } else if (const char* d = firstDifference(a, typed.value())) {
                    report.fail("P4 mismatch", it, d);
                }
            }
        }

        // P5
        std::vector<uint8_t> m = withSchema;
        mutate(r, m);
        if (m.size() >= kFileHeaderSize && (r.next() & 1U) != 0) {
            storeLe64(m.data() + 24, m.size() - kFileHeaderSize); // keep payloadSize consistent half the time
        }
        Doc accepted;
        if (BinaryReader::readDocument(m, accepted, mutatedRead)) {
            ++typedAccepted;
            auto w1 = BinaryWriter::writeDocument(accepted);
            if (!w1) {
                report.fail("P5 rewrite", it, w1.status().toString());
            } else {
                auto o2 = BinaryReader::readDocument<Doc>(w1.value());
                if (!o2) {
                    report.fail("P5 reread", it, o2.status().toString());
                } else if (const char* d = firstDifference(accepted, o2.value())) {
                    report.fail("P5 unstable", it, d);
                }
            }
        }
        auto dyn = DynamicDocument::readFromBytes(m, mutatedRead);
        if (dyn) {
            ++dynamicAccepted;
            auto w1 = dyn.value().writeToBytes();
            if (!w1) {
                report.fail("P5 dynamic rewrite", it, w1.status().toString());
            } else {
                auto d2 = DynamicDocument::readFromBytes(w1.value());
                if (!d2) {
                    report.fail("P5 dynamic reread", it, d2.status().toString());
                } else {
                    auto w2 = d2.value().writeToBytes();
                    if (!w2 || w2.value() != w1.value()) report.fail("P5 dynamic not idempotent", it, "");
                    auto diffs = DynamicDocument::diff(dyn.value(), d2.value());
                    if (!diffs.empty()) report.fail("P5 dynamic diff", it, diffs[0].path);
                }
                auto j = convertDynamicBinaryToJson(w1.value());
                if (j) {
                    auto jb = convertDynamicJsonToBinary(j.value());
                    if (!jb) {
                        report.fail("P5 dynamic json", it, jb.status().toString());
                    } else {
                        auto j2 = convertDynamicBinaryToJson(jb.value());
                        if (!j2 || j2.value() != j.value()) report.fail("P5 dynamic json unstable", it, "");
                    }
                }
            }
        }

        // P6
        static constexpr char kJsonChars[] = "{}[]\",:0123456789-+.eE\\nt\x01\x80";
        static constexpr char kJsonInsert[] = "{}[]\",:9e-\\u";
        std::string jm = js ? js.value() : std::string("{}");
        for (int e = 1 + static_cast<int>(r.index(3)); e != 0 && !jm.empty(); --e) {
            switch (r.next() % 3) {
                case 0: jm[r.index(jm.size())] = kJsonChars[r.index(sizeof kJsonChars - 1)]; break;
                case 1: jm.erase(r.index(jm.size()), 1); break;
                default: jm.insert(r.index(jm.size() + 1), 1, kJsonInsert[r.index(sizeof kJsonInsert - 1)]); break;
            }
        }
        JsonReadOptions jo;
        jo.limits = mutatedRead.limits;
        Doc jout;
        if (JsonReader::readFromString(jm, jout, jo)) {
            ++jsonAccepted;
            auto w = JsonWriter::writeToString(jout);
            if (!w) {
                report.fail("P6 rewrite", it, w.status().toString());
            } else {
                auto o2 = JsonReader::readFromString<Doc>(w.value());
                if (!o2) {
                    report.fail("P6 reread", it, o2.status().toString());
                } else if (const char* d = firstDifference(jout, o2.value())) {
                    report.fail("P6 unstable", it, d);
                }
            }
        }
        (void)convertDynamicJsonToBinary(jm, jo);

        // P7
        if (delta) {
            std::vector<uint8_t> dm = delta.value();
            mutate(r, dm);
            Doc target = BinaryReader::readDocument<Doc>(BinaryWriter::writeDocument(a).value()).value();
            DeltaOptions dopts;
            dopts.limits = mutatedRead.limits;
            (void)DeltaCodec::applyDeltaBytes(target, dm, dopts);
        }
    }
    std::printf("[PropertyFuzz] iterations=%d typedAccepted=%ld dynamicAccepted=%ld jsonAccepted=%ld failures=%d\n",
                iterations, typedAccepted, dynamicAccepted, jsonAccepted, report.failures());
    return report.failures() == 0 ? 0 : 1;
}

// Writes `count` seeds per decoder of cykive_libfuzzer (first byte selects the decoder).
int writeSeeds(const char* dir, int count) {
    Rng r{0xC0FFEEULL};
    WriteOptions embedded;
    embedded.embedSchema = true;
    int written = 0;
    const auto save = [&](int kind, int index, const uint8_t* data, size_t size) {
        char path[1024];
        std::snprintf(path, sizeof path, "%s/seed_%d_%04d", dir, kind, index);
        std::ofstream f(path, std::ios::binary);
        const char tag = static_cast<char>(kind);
        f.write(&tag, 1);
        f.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
        f.close();
        if (f) ++written;
    };
    for (int i = 0; i < count; ++i) {
        const Doc a = randomDoc(r);
        const Doc b = randomDoc(r);
        const auto typed = BinaryWriter::writeDocument(a).value();
        save(0, i, typed.data(), typed.size());
        const auto dyn = BinaryWriter::writeDocument(a, embedded).value();
        save(1, i, dyn.data(), dyn.size());
        const std::string js = JsonWriter::writeToString(a).value();
        save(2, i, reinterpret_cast<const uint8_t*>(js.data()), js.size());
        Doc base;
        base.title = "baseline";
        base.leaves.resize(2);
        const auto delta = DeltaCodec::encodeDelta(base, b).value();
        save(3, i, delta.data(), delta.size());
    }
    std::printf("[PropertyFuzz] wrote %d seed files to %s\n", written, dir);
    return written == count * 4 ? 0 : 1;
}

} // namespace fz

int main(int argc, char** argv) {
    if (argc > 2 && std::strcmp(argv[1], "--seeds") == 0) {
        return fz::writeSeeds(argv[2], argc > 3 ? std::atoi(argv[3]) : 64);
    }
    const int iterations = argc > 1 ? std::atoi(argv[1]) : 2000;
    const uint64_t seed = argc > 2 ? std::strtoull(argv[2], nullptr, 0) : 0x1234567ULL;
    return fz::run(iterations, seed);
}
