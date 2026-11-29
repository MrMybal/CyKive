// libFuzzer entry point (Clang: -fsanitize=fuzzer,address). Build with
//   cmake -DCMAKE_CXX_COMPILER=clang++ -DCYKIVE_BUILD_LIBFUZZER=ON ...
// then run e.g. `cykive_libfuzzer -max_total_time=300 corpus/`.
//
// The first input byte selects the decoder; the rest is the untrusted payload. Every decoder
// must reject or accept without crashing, and anything accepted must re-encode to a stable form.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <string_view>

#include "FuzzTypes.h"

namespace {

using namespace cykive;

[[noreturn]] void invariantBroken() {
    std::abort();
}

ReadOptions fuzzReadOptions() {
    ReadOptions ro;
    ro.limits.verifyChecksum = false;
    ro.limits.maxTotalAllocationBytes = 8ULL << 20;
    ro.limits.maxSequenceElements = 100000;
    ro.limits.maxStringBytes = 1U << 20;
    return ro;
}

void fuzzTypedBinary(std::span<const uint8_t> data) {
    fz::Doc doc;
    if (!BinaryReader::readDocument(data, doc, fuzzReadOptions())) return;
    auto rewritten = BinaryWriter::writeDocument(doc);
    if (!rewritten) invariantBroken();
    fz::Doc again;
    if (!BinaryReader::readDocument(rewritten.value(), again)) invariantBroken();
    auto second = BinaryWriter::writeDocument(again);
    if (!second || second.value() != rewritten.value()) invariantBroken();
}

void fuzzDynamicBinary(std::span<const uint8_t> data) {
    auto doc = DynamicDocument::readFromBytes(data, fuzzReadOptions());
    if (!doc) return;
    auto bytes = doc.value().writeToBytes();
    if (!bytes) invariantBroken();
    auto again = DynamicDocument::readFromBytes(bytes.value());
    if (!again) invariantBroken();
    auto second = again.value().writeToBytes();
    if (!second || second.value() != bytes.value()) invariantBroken();
}

void fuzzJson(std::span<const uint8_t> data) {
    const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
    JsonReadOptions jo;
    jo.limits = fuzzReadOptions().limits;
    fz::Doc doc;
    if (JsonReader::readFromString(text, doc, jo)) {
        auto out = JsonWriter::writeToString(doc);
        if (!out) invariantBroken();
        if (!JsonReader::readFromString<fz::Doc>(out.value())) invariantBroken();
    }
    (void)convertDynamicJsonToBinary(text, jo);
}

void fuzzDelta(std::span<const uint8_t> data) {
    fz::Doc target;
    target.title = "baseline";
    target.leaves.resize(2);
    DeltaOptions opts;
    opts.limits = fuzzReadOptions().limits;
    (void)DeltaCodec::applyDeltaBytes(target, data, opts);
    BitReader reader(data, opts.limits);
    (void)DeltaCodec::applyDeltaBody(target, reader, opts);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size == 0) return 0;
    const std::span<const uint8_t> payload(data + 1, size - 1);
    switch (data[0] & 3U) {
        case 0: fuzzTypedBinary(payload); break;
        case 1: fuzzDynamicBinary(payload); break;
        case 2: fuzzJson(payload); break;
        default: fuzzDelta(payload); break;
    }
    return 0;
}
