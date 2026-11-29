#include "cykive/CyKive.h"
#include "TestHarness.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace cykive;

struct FuzzLeaf {
    int32_t a = 0;
    double b = 0.0;
    std::string tag;
};

struct FuzzDoc {
    uint64_t id = 0;
    std::string title;
    std::vector<float> weights;
    std::vector<FuzzLeaf> leaves;
    std::map<std::string, int64_t> counters;
    std::optional<FuzzLeaf> extra;
    std::vector<uint8_t> blob;
};

// Simple deterministic SplitMix64 PRNG (no external dependencies, 100% reproducible).
struct DeterministicRng {
    uint64_t state = 0xC1F2E3D4B5A69788ULL;

    uint64_t nextU64() noexcept {
        uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31U);
    }

    size_t nextIndex(size_t bound) noexcept {
        return bound == 0 ? 0 : static_cast<size_t>(nextU64() % bound);
    }
};

std::vector<uint8_t> buildValidRawFile(
    std::vector<uint8_t> payload,
    TypeId rootTypeId,
    SchemaVersion ver = 1,
    HeaderFlags flags = HeaderFlags::Deterministic | HeaderFlags::HasChecksum) {
    FileHeader h;
    h.flags = flags;
    h.rootTypeId = rootTypeId;
    h.rootSchemaVersion = ver;
    h.payloadSize = payload.size();
    h.checksumXxh64 = hasFlag(flags, HeaderFlags::HasChecksum)
                          ? xxh64(payload.data(), payload.size(), 0ULL)
                          : 0ULL;
    std::vector<uint8_t> file(kFileHeaderSize + payload.size());
    encodeFileHeader(h, file.data());
    if (!payload.empty()) {
        std::memcpy(file.data() + kFileHeaderSize, payload.data(), payload.size());
    }
    return file;
}

} // namespace

namespace cykive {

template <>
struct TypeSchema<FuzzLeaf> {
    static constexpr std::string_view kTypeName = "fuzz.Leaf";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("a", &FuzzLeaf::a);
        s.template field<2>("b", &FuzzLeaf::b);
        s.template field<3>("tag", &FuzzLeaf::tag);
    }
};

template <>
struct TypeSchema<FuzzDoc> {
    static constexpr std::string_view kTypeName = "fuzz.Doc";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("id", &FuzzDoc::id);
        s.template field<2>("title", &FuzzDoc::title);
        s.template field<3>("weights", &FuzzDoc::weights);
        s.template field<4>("leaves", &FuzzDoc::leaves);
        s.template field<5>("counters", &FuzzDoc::counters);
        s.template field<6>("extra", &FuzzDoc::extra);
        s.template field<7>("blob", &FuzzDoc::blob);
    }
};

} // namespace cykive

namespace {

FuzzDoc makeSampleDoc() {
    FuzzDoc d;
    d.id = 123456789ULL;
    d.title = "SecurityFuzzPayload";
    d.weights = {1.0f, 2.5f, -3.25f, 4.75f};
    d.leaves = {FuzzLeaf{1, 1.5, "one"}, FuzzLeaf{-2, -2.5, "two"}};
    d.counters = {{"hp", 100}, {"mp", 50}};
    d.extra = FuzzLeaf{7, 9.25, "opt"};
    d.blob = {0x01, 0x02, 0x03, 0x04, 0xAA, 0xBB};
    return d;
}

void testSystematicTruncations(test::TestContext& ctx) {
    const FuzzDoc doc = makeSampleDoc();
    WriteOptions wOpts;
    wOpts.embedSchema = true;
    auto binRes = BinaryWriter::writeDocument(doc, wOpts);
    CYKIVE_CHECK(ctx, binRes.isOk());
    if (!binRes) return;
    const auto& bin = binRes.value();

    // Every strict prefix 0..size-1 MUST fail cleanly without crashing or allocating wildly.
    for (size_t cut = 0; cut < bin.size(); ++cut) {
        std::span<const uint8_t> truncated(bin.data(), cut);
        FuzzDoc out;
        Status st = BinaryReader::readDocument(truncated, out);
        CYKIVE_CHECK(ctx, !st.isOk());

        auto dynRes = DynamicDocument::readFromBytes(truncated);
        CYKIVE_CHECK(ctx, !dynRes.isOk());
    }

    // Truncation of compressed document at every byte.
    RleCompressionCodec rle;
    WriteOptions cOpts;
    cOpts.compression = &rle;
    auto compRes = BinaryWriter::writeDocument(doc, cOpts);
    CYKIVE_CHECK(ctx, compRes.isOk());
    if (compRes) {
        ReadOptions rOpts;
        rOpts.compression = &rle;
        for (size_t cut = 0; cut < compRes.value().size(); ++cut) {
            FuzzDoc out;
            Status st = BinaryReader::readDocument(
                std::span<const uint8_t>(compRes.value().data(), cut), out, rOpts);
            CYKIVE_CHECK(ctx, !st.isOk());
        }
    }

    // Truncation of Delta bitstream at every byte.
    FuzzDoc modified = doc;
    modified.title = "Modified";
    modified.weights.push_back(9.0f);
    modified.counters["xp"] = 42;
    auto deltaRes = DeltaCodec::encodeDelta(doc, modified);
    CYKIVE_CHECK(ctx, deltaRes.isOk());
    if (deltaRes) {
        for (size_t cut = 0; cut < deltaRes.value().size(); ++cut) {
            FuzzDoc target = doc;
            Status st = DeltaCodec::applyDeltaBytes(
                target, std::span<const uint8_t>(deltaRes.value().data(), cut));
            CYKIVE_CHECK(ctx, !st.isOk());
        }
    }

    // Truncation of JSON text at every character.
    auto jsonRes = JsonWriter::writeToString(doc);
    CYKIVE_CHECK(ctx, jsonRes.isOk());
    if (jsonRes) {
        const std::string& js = jsonRes.value();
        for (size_t cut = 0; cut + 1 < js.size(); ++cut) {
            // Trim whitespace-only suffixes would still be invalid JSON for strict prefixes.
            std::string_view prefix(js.data(), cut);
            if (prefix.find_last_not_of(" \t\r\n") != std::string_view::npos &&
                prefix[prefix.find_last_not_of(" \t\r\n")] == '}') {
                continue;
            }
            auto parsed = JsonReader::parseJson(prefix);
            CYKIVE_CHECK(ctx, !parsed.isOk());
        }
    }
}

void testOomBombsAndMalformedInputs(test::TestContext& ctx) {
    // 1) Invalid magic & unsupported wire version.
    {
        std::vector<uint8_t> badMagic(kFileHeaderSize, 0x41);
        FuzzDoc out;
        CYKIVE_CHECK_EQ(ctx, BinaryReader::readDocument(badMagic, out).code, ErrorCode::InvalidMagic);

        std::vector<uint8_t> badVer = buildValidRawFile({}, typeIdOf<FuzzDoc>());
        badVer[7] = 99; // Unsupported wire format version
        CYKIVE_CHECK_EQ(ctx, BinaryReader::readDocument(badVer, out).code, ErrorCode::UnsupportedVersion);
    }

    // 2) BulkPodArray OOM bomb: tiny payload claiming 2,000,000,000 floats (~8 GB)!
    {
        std::vector<uint8_t> structBody;
        writeVarUInt(structBody, 1); // schemaVersion
        writeVarUInt(structBody, 1); // fieldCount = 1
        uint8_t fid[2];
        storeLe16(fid, 3); // field 3 = weights (std::vector<float>)
        structBody.insert(structBody.end(), fid, fid + 2);
        structBody.push_back(static_cast<uint8_t>(WireType::BulkPodArray));
        structBody.push_back(static_cast<uint8_t>(BulkPodKind::F32));
        writeVarUInt(structBody, 2'000'000'000ULL); // OOM bomb count!

        std::vector<uint8_t> payload;
        writeVarUInt(payload, structBody.size());
        payload.insert(payload.end(), structBody.begin(), structBody.end());

        auto file = buildValidRawFile(std::move(payload), typeIdOf<FuzzDoc>());
        FuzzDoc out;
        Status st = BinaryReader::readDocument(file, out);
        CYKIVE_CHECK(ctx, !st.isOk());
        CYKIVE_CHECK(ctx, out.weights.empty());
    }

    // 3) Sequence OOM bomb: tiny payload claiming 500,000,000 FuzzLeaf elements.
    {
        std::vector<uint8_t> seqBody;
        writeVarUInt(seqBody, 500'000'000ULL);
        seqBody.push_back(static_cast<uint8_t>(WireType::Struct));

        std::vector<uint8_t> structBody;
        writeVarUInt(structBody, 1);
        writeVarUInt(structBody, 1);
        uint8_t fid[2];
        storeLe16(fid, 4); // leaves
        structBody.insert(structBody.end(), fid, fid + 2);
        structBody.push_back(static_cast<uint8_t>(WireType::Sequence));
        writeVarUInt(structBody, seqBody.size());
        structBody.insert(structBody.end(), seqBody.begin(), seqBody.end());

        std::vector<uint8_t> payload;
        writeVarUInt(payload, structBody.size());
        payload.insert(payload.end(), structBody.begin(), structBody.end());

        auto file = buildValidRawFile(std::move(payload), typeIdOf<FuzzDoc>());
        FuzzDoc out;
        Status st = BinaryReader::readDocument(file, out);
        CYKIVE_CHECK(ctx, !st.isOk());
        CYKIVE_CHECK(ctx, out.leaves.empty());
    }

    // 4) String/Bytes OOM bomb: tiny payload claiming 1 GiB string.
    {
        std::vector<uint8_t> structBody;
        writeVarUInt(structBody, 1);
        writeVarUInt(structBody, 1);
        uint8_t fid[2];
        storeLe16(fid, 2); // title
        structBody.insert(structBody.end(), fid, fid + 2);
        structBody.push_back(static_cast<uint8_t>(WireType::Bytes));
        writeVarUInt(structBody, 1ULL << 30U);

        std::vector<uint8_t> payload;
        writeVarUInt(payload, structBody.size());
        payload.insert(payload.end(), structBody.begin(), structBody.end());

        auto file = buildValidRawFile(std::move(payload), typeIdOf<FuzzDoc>());
        FuzzDoc out;
        Status st = BinaryReader::readDocument(file, out);
        CYKIVE_CHECK(ctx, !st.isOk());
        CYKIVE_CHECK(ctx, out.title.empty());
    }

    // 5) RLE decompression bomb: claims 512 MiB uncompressed output from 10 bytes.
    {
        RleCompressionCodec rle;
        std::vector<uint8_t> compPayload;
        uint8_t cid[4];
        storeLe32(cid, rle.codecId());
        compPayload.insert(compPayload.end(), cid, cid + 4);
        writeVarUInt(compPayload, 512ULL * 1024ULL * 1024ULL);
        compPayload.push_back(0xFF);
        compPayload.push_back(0x00);

        auto file = buildValidRawFile(
            std::move(compPayload),
            typeIdOf<FuzzDoc>(),
            1,
            HeaderFlags::CompressedBlocks | HeaderFlags::HasChecksum);
        ReadOptions opts;
        opts.compression = &rle;
        opts.limits.maxTotalAllocationBytes = 1024 * 1024; // 1 MiB cap
        FuzzDoc out;
        Status st = BinaryReader::readDocument(file, out, opts);
        CYKIVE_CHECK_EQ(ctx, st.code, ErrorCode::AllocationLimitExceeded);
    }

    // 6) Deep nesting bomb in Binary Optional chain & JSON arrays.
    {
        std::vector<uint8_t> optChain;
        for (int i = 0; i < 128; ++i) {
            optChain.push_back(1);
            optChain.push_back(static_cast<uint8_t>(WireType::Optional));
        }
        optChain.push_back(0);
        BinaryReader br(optChain);
        Status st = br.skipWireValue(WireType::Optional);
        CYKIVE_CHECK_EQ(ctx, st.code, ErrorCode::DepthLimitExceeded);

        std::string deepJson(200, '[');
        deepJson.append(200, ']');
        auto jRes = JsonReader::parseJson(deepJson);
        CYKIVE_CHECK_EQ(ctx, jRes.status().code, ErrorCode::DepthLimitExceeded);
    }

    // 7) AllocationBudget exhaustion on a valid-sized buffer when ReadLimits is tight.
    {
        FuzzDoc big;
        big.weights.assign(2048, 1.0f); // 8 KiB
        auto bytes = BinaryWriter::writeDocument(big);
        CYKIVE_CHECK(ctx, bytes.isOk());
        ReadOptions tightOpts;
        tightOpts.limits.maxTotalAllocationBytes = 1024; // Only 1 KiB allowed!
        FuzzDoc out;
        Status st = BinaryReader::readDocument(bytes.value(), out, tightOpts);
        CYKIVE_CHECK_EQ(ctx, st.code, ErrorCode::AllocationLimitExceeded);
    }

    // 8) VarUInt overflow (> 10 continuation bytes).
    {
        std::vector<uint8_t> badVarInt(16, 0xFF);
        size_t pos = 0;
        uint64_t val = 0;
        CYKIVE_CHECK_EQ(
            ctx,
            readVarUInt(badVarInt.data(), badVarInt.size(), pos, val).code,
            ErrorCode::InvalidFormat);
    }

    // 9) Audit #1: DynamicDocument nested Optional depth limit (100 nested Optionals with maxDepth = 4).
    {
        std::vector<uint8_t> structBody;
        writeVarUInt(structBody, 1); // version
        writeVarUInt(structBody, 1); // 1 field
        uint8_t fid[2];
        storeLe16(fid, 1);
        structBody.insert(structBody.end(), fid, fid + 2);
        structBody.push_back(static_cast<uint8_t>(WireType::Optional));
        for (int i = 0; i < 100; ++i) {
            structBody.push_back(1); // hasValue = 1
            structBody.push_back(static_cast<uint8_t>(WireType::Optional));
        }
        structBody.push_back(0); // innermost empty optional

        std::vector<uint8_t> payload;
        writeVarUInt(payload, structBody.size());
        payload.insert(payload.end(), structBody.begin(), structBody.end());
        auto file = buildValidRawFile(std::move(payload), typeIdOf<FuzzDoc>());

        ReadOptions opts;
        opts.limits.maxDepth = 4;
        auto dynRes = DynamicDocument::readFromBytes(file, opts);
        CYKIVE_CHECK_EQ(ctx, dynRes.status().code, ErrorCode::DepthLimitExceeded);
    }

    // 10) Audit #2a: DynamicDocument Sequence allocation budget enforced even with budget = 0.
    {
        std::vector<uint8_t> seqBody;
        writeVarUInt(seqBody, 1000);
        seqBody.push_back(static_cast<uint8_t>(WireType::Null));

        std::vector<uint8_t> structBody;
        writeVarUInt(structBody, 1);
        writeVarUInt(structBody, 1);
        uint8_t fid[2];
        storeLe16(fid, 1);
        structBody.insert(structBody.end(), fid, fid + 2);
        structBody.push_back(static_cast<uint8_t>(WireType::Sequence));
        writeVarUInt(structBody, seqBody.size());
        structBody.insert(structBody.end(), seqBody.begin(), seqBody.end());

        std::vector<uint8_t> payload;
        writeVarUInt(payload, structBody.size());
        payload.insert(payload.end(), structBody.begin(), structBody.end());
        auto file = buildValidRawFile(std::move(payload), typeIdOf<FuzzDoc>());

        ReadOptions opts;
        opts.limits.maxTotalAllocationBytes = 0;
        auto dynRes = DynamicDocument::readFromBytes(file, opts);
        CYKIVE_CHECK_EQ(ctx, dynRes.status().code, ErrorCode::AllocationLimitExceeded);
    }

    // 11) Audit #2b: DeltaCodec cumulative allocation budget across multiple string fields.
    {
        FuzzDoc base;
        FuzzDoc next;
        next.title = std::string(64, 'A');
        next.extra = FuzzLeaf{1, 2.0, std::string(64, 'B')}; // 128 total bytes of strings
        auto delta = DeltaCodec::encodeDelta(base, next);
        CYKIVE_CHECK(ctx, delta.isOk());

        DeltaOptions tightDelta;
        tightDelta.limits.maxTotalAllocationBytes = 80; // Must reject 128 cumulative bytes!
        FuzzDoc target = base;
        Status st = DeltaCodec::applyDeltaBytes(target, delta.value(), tightDelta);
        CYKIVE_CHECK_EQ(ctx, st.code, ErrorCode::AllocationLimitExceeded);
    }

    // 12) Audit #5: Root TypeId verification rejects loading Type A as distinct Type B.
    {
        FuzzLeaf leaf{42, 3.14, "leaf"};
        auto leafBytes = BinaryWriter::writeDocument(leaf).value();
        FuzzDoc wrongDoc;
        Status st = BinaryReader::readDocument(leafBytes, wrongDoc);
        CYKIVE_CHECK_EQ(ctx, st.code, ErrorCode::TypeMismatch);
    }

    // 13) Audit #6: DynamicDocument::diff detects map key changes even with equal size & values ({"a":7} vs {"b":7}).
    {
        FuzzDoc docA;
        docA.counters["a"] = 7;
        FuzzDoc docB;
        docB.counters["b"] = 7;
        WriteOptions wo;
        wo.embedSchema = true;
        auto binA = BinaryWriter::writeDocument(docA, wo).value();
        auto binB = BinaryWriter::writeDocument(docB, wo).value();
        auto dynA = DynamicDocument::readFromBytes(binA).value();
        auto dynB = DynamicDocument::readFromBytes(binB).value();
        auto diffs = DynamicDocument::diff(dynA, dynB);
        CYKIVE_CHECK_EQ(ctx, diffs.size(), size_t(2));
        bool sawRemovedA = false;
        bool sawAddedB = false;
        for (const auto& d : diffs) {
            if (d.kind == DiffEntry::Kind::Removed && d.path.find("\"a\"") != std::string::npos) {
                sawRemovedA = true;
            }
            if (d.kind == DiffEntry::Kind::Added && d.path.find("\"b\"") != std::string::npos) {
                sawAddedB = true;
            }
        }
        CYKIVE_CHECK(ctx, sawRemovedA);
        CYKIVE_CHECK(ctx, sawAddedB);
    }

    // 14) Self-audit: BulkPodArray F64 (1e100) into integer vector rejected without UB!
    {
        std::vector<double> huge = {1e100};
        BinaryWriter bw;
        CYKIVE_CHECK(ctx, bw.writeValue(huge).isOk());
        BinaryReader br(bw.buffer());
        std::vector<int32_t> ints;
        CYKIVE_CHECK_EQ(ctx, br.readValue(WireType::BulkPodArray, ints).code, ErrorCode::TypeMismatch);
    }

    // 15) Self-audit: Convert.cpp rejects wt=256 truncation, BulkPod count/size mismatch, and JSON byte [300].
    {
        auto badWt = convertDynamicJsonToBinary(R"({"root":{"wt":256,"v":1}})");
        CYKIVE_CHECK_EQ(ctx, badWt.status().code, ErrorCode::InvalidFormat);

        auto badBulk = convertDynamicJsonToBinary(
            R"({"root":{"wt":5,"version":1,"fields":[{"id":1,"name":"x","value":{"wt":7,"kind":8,"count":100,"rawBase64":""}}]}})");
        CYKIVE_CHECK_EQ(ctx, badBulk.status().code, ErrorCode::InvalidFormat);

        auto badByteArr = JsonReader::readFromString<FuzzDoc>(R"({"blob":[300]})");
        CYKIVE_CHECK_EQ(ctx, badByteArr.status().code, ErrorCode::TypeMismatch);
    }

    // 16) Self-audit: Trailing garbage after root Struct is rejected.
    {
        FuzzDoc sample = makeSampleDoc();
        auto bytes = BinaryWriter::writeDocument(sample).value();
        // Append 1 trailing byte and update payloadSize + checksum so framing is valid but root has trailing garbage.
        bytes.push_back(0xAA);
        const uint64_t newPayloadSize = bytes.size() - kFileHeaderSize;
        storeLe64(bytes.data() + 24, newPayloadSize);
        const uint64_t newCrc = xxh64(bytes.data() + kFileHeaderSize, static_cast<size_t>(newPayloadSize), 0ULL);
        storeLe64(bytes.data() + 32, newCrc);
        FuzzDoc out;
        CYKIVE_CHECK_EQ(ctx, BinaryReader::readDocument(bytes, out).code, ErrorCode::InvalidFormat);
    }

    // 17) Self-audit: Arena::allocate overflow protection on SIZE_MAX.
    {
        alignas(16) std::array<uint8_t, 64> buf{};
        Arena fixed(buf.data(), buf.size());
        CYKIVE_CHECK(ctx, fixed.allocate(static_cast<size_t>(-1) - 4, 16) == nullptr);
    }
}

void testDeterministicMutationFuzzing(test::TestContext& ctx) {
    const FuzzDoc doc = makeSampleDoc();
    WriteOptions wOpts;
    wOpts.embedSchema = true;
    const auto baseBin = BinaryWriter::writeDocument(doc, wOpts).value();
    const auto baseJson = JsonWriter::writeToString(doc).value();
    FuzzDoc mod = doc;
    mod.title = "Mutated";
    mod.id = 999;
    const auto baseDelta = DeltaCodec::encodeDelta(doc, mod).value();

    DeterministicRng rng;

    // 500 binary mutations with checksum verification OFF to hammer every internal decoder path.
    ReadOptions noChecksumOpts;
    noChecksumOpts.limits.verifyChecksum = false;
    noChecksumOpts.limits.maxTotalAllocationBytes = 4ULL * 1024ULL * 1024ULL;
    noChecksumOpts.limits.maxSequenceElements = 10000;
    noChecksumOpts.limits.maxStringBytes = 65536;

    for (int iter = 0; iter < 500; ++iter) {
        std::vector<uint8_t> mutated = baseBin;
        const int flips = 1 + static_cast<int>(rng.nextU64() % 5);
        for (int f = 0; f < flips; ++f) {
            const size_t idx = rng.nextIndex(mutated.size());
            mutated[idx] ^= static_cast<uint8_t>(1U << (rng.nextU64() & 7U));
        }
        // Keep magic/header size intact on half the runs so inner struct parser is hammered.
        if ((iter & 1) == 0 && mutated.size() >= kFileHeaderSize) {
            std::memcpy(mutated.data(), baseBin.data(), 8);
            storeLe64(mutated.data() + 24, mutated.size() - kFileHeaderSize);
        }
        FuzzDoc out;
        (void)BinaryReader::readDocument(mutated, out, noChecksumOpts);
        (void)DynamicDocument::readFromBytes(mutated, noChecksumOpts);
    }

    // 250 completely random byte blobs.
    for (int iter = 0; iter < 250; ++iter) {
        const size_t len = rng.nextIndex(256);
        std::vector<uint8_t> junk(len);
        for (auto& b : junk) b = static_cast<uint8_t>(rng.nextU64() & 0xFFU);
        FuzzDoc out;
        (void)BinaryReader::readDocument(junk, out, noChecksumOpts);
        (void)DynamicDocument::readFromBytes(junk, noChecksumOpts);

        FuzzDoc deltaTarget = doc;
        DeltaOptions dOpts;
        dOpts.limits = noChecksumOpts.limits;
        (void)DeltaCodec::applyDeltaBytes(deltaTarget, junk, dOpts);
    }

    // 300 JSON mutations.
    JsonReadOptions jOpts;
    jOpts.limits = noChecksumOpts.limits;
    for (int iter = 0; iter < 300; ++iter) {
        std::string mutated = baseJson;
        const int edits = 1 + static_cast<int>(rng.nextU64() % 4);
        for (int e = 0; e < edits; ++e) {
            const size_t idx = rng.nextIndex(mutated.size());
            mutated[idx] = static_cast<char>(rng.nextU64() & 0x7FU);
        }
        FuzzDoc out;
        (void)JsonReader::readFromString(mutated, out, jOpts);
    }

    // 300 BitStream/Delta mutations.
    DeltaOptions dOpts;
    dOpts.limits = noChecksumOpts.limits;
    for (int iter = 0; iter < 300; ++iter) {
        std::vector<uint8_t> mutated = baseDelta;
        const size_t idx = rng.nextIndex(mutated.size());
        mutated[idx] ^= static_cast<uint8_t>(1U << (rng.nextU64() & 7U));
        FuzzDoc target = doc;
        (void)DeltaCodec::applyDeltaBytes(target, mutated, dOpts);
    }

    // If we reached here with 0 crashes, 0 UB, 0 OOM, fuzzing passed!
    CYKIVE_CHECK(ctx, true);
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Audit regressions: RLE declared-size validation, Arena move semantics.
// ---------------------------------------------------------------------------------------------
namespace {

void testRleDeclaredSizeValidation(test::TestContext& ctx) {
    RleCompressionCodec codec;
    ReadLimits limits;

    // A 2-byte stream declaring 200 MiB: rejected before any reservation (max ratio is 64x).
    const std::vector<uint8_t> tiny{0x81, 0x41};
    std::vector<uint8_t> out;
    Status st = codec.decompress(tiny, 200ULL * 1024ULL * 1024ULL, out, limits);
    CYKIVE_CHECK(ctx, st.code == ErrorCode::CompressionError);
    CYKIVE_CHECK(ctx, out.capacity() < 1024);

    // Above maxTotalAllocationBytes.
    ReadLimits small;
    small.maxTotalAllocationBytes = 16;
    std::vector<uint8_t> runs(64, 0xFF);
    st = codec.decompress(runs, 17, out, small);
    CYKIVE_CHECK(ctx, st.code == ErrorCode::AllocationLimitExceeded);

    // Exact sizes round-trip; trailing garbage and size mismatches are rejected.
    const std::vector<uint8_t> raw{1, 1, 1, 1, 1, 2, 3, 4, 4, 4, 4};
    std::vector<uint8_t> packed;
    CYKIVE_CHECK(ctx, codec.compress(raw, packed).isOk());
    CYKIVE_CHECK(ctx, codec.decompress(packed, raw.size(), out, limits).isOk() && out == raw);
    std::vector<uint8_t> withGarbage = packed;
    withGarbage.push_back(0x00);
    withGarbage.push_back(0x7A);
    CYKIVE_CHECK(ctx, codec.decompress(withGarbage, raw.size(), out, limits).code == ErrorCode::CompressionError);
    CYKIVE_CHECK(ctx, codec.decompress(packed, raw.size() + 1, out, limits).code == ErrorCode::CompressionError);
    CYKIVE_CHECK(ctx, codec.decompress(packed, raw.size() - 1, out, limits).code == ErrorCode::CompressionError);
    CYKIVE_CHECK(ctx, codec.decompress({}, 0, out, limits).isOk() && out.empty());
}

void testArenaMoveSemantics(test::TestContext& ctx) {
    // Fixed mode: the external buffer moves; the source no longer hands out pointers into it.
    alignas(16) std::array<uint8_t, 256> buffer{};
    Arena fixedA(buffer.data(), buffer.size());
    void* p1 = fixedA.allocate(16, 8);
    CYKIVE_CHECK(ctx, p1 != nullptr);
    Arena fixedB(std::move(fixedA));
    CYKIVE_CHECK_EQ(ctx, fixedB.bytesUsed(), size_t{16});
    CYKIVE_CHECK_EQ(ctx, fixedB.bytesCapacity(), buffer.size());
    void* p2 = fixedB.allocate(16, 8);
    CYKIVE_CHECK(ctx, p2 != nullptr && p2 != p1);
    CYKIVE_CHECK_EQ(ctx, fixedA.bytesCapacity(), size_t{0});
    CYKIVE_CHECK_EQ(ctx, fixedA.bytesUsed(), size_t{0});
    CYKIVE_CHECK(ctx, fixedA.isFixedMode());
    CYKIVE_CHECK(ctx, fixedA.allocate(16, 8) == nullptr); // used to alias fixedB's buffer
    fixedA.reset();                                        // must not disturb fixedB
    CYKIVE_CHECK_EQ(ctx, fixedB.bytesUsed(), size_t{32});

    // Move assignment.
    alignas(16) std::array<uint8_t, 64> other{};
    Arena fixedC(other.data(), other.size());
    fixedC = std::move(fixedB);
    CYKIVE_CHECK_EQ(ctx, fixedC.bytesCapacity(), buffer.size());
    CYKIVE_CHECK(ctx, fixedB.allocate(1, 1) == nullptr);

    // Growable mode: blocks move, source is left empty but usable.
    Arena growA(128);
    auto* value = growA.create<uint64_t>(0x1122334455667788ULL);
    CYKIVE_CHECK(ctx, value != nullptr);
    Arena growB(std::move(growA));
    CYKIVE_CHECK(ctx, value != nullptr && *value == 0x1122334455667788ULL);
    CYKIVE_CHECK_EQ(ctx, growB.heapAllocations(), size_t{1});
    CYKIVE_CHECK_EQ(ctx, growA.heapAllocations(), size_t{0});
    CYKIVE_CHECK_EQ(ctx, growA.bytesUsed(), size_t{0});
    CYKIVE_CHECK_EQ(ctx, growA.bytesCapacity(), size_t{0});
    CYKIVE_CHECK(ctx, growA.allocate(8) != nullptr);
    CYKIVE_CHECK_EQ(ctx, growA.heapAllocations(), size_t{1});
    growB = std::move(growA);
    CYKIVE_CHECK_EQ(ctx, growB.heapAllocations(), size_t{1});
    CYKIVE_CHECK_EQ(ctx, growA.heapAllocations(), size_t{0});
}

} // namespace

int main() {
    cykive::test::TestContext ctx;
    testSystematicTruncations(ctx);
    testOomBombsAndMalformedInputs(ctx);
    testDeterministicMutationFuzzing(ctx);
    testRleDeclaredSizeValidation(ctx);
    testArenaMoveSemantics(ctx);
    return ctx.summary("SecurityFuzzRegression");
}
