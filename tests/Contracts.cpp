#include "cykive/CyKive.h"
#include "TestHarness.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace {

using namespace cykive;

// Compile-time ABI & TypeId contracts.
static_assert(sizeof(TypeId) == 8);
static_assert(sizeof(FieldId) == 2);
static_assert(sizeof(SchemaVersion) == 4);
static_assert(sizeof(WireType) == 1);
static_assert(sizeof(BulkPodKind) == 1);
static_assert(xxh64(std::string_view(""), 0ULL) == 0xEF46DB3751D8E999ULL);
static_assert(xxh64(std::string_view(""), 0x9E3779B1ULL) == 0xAC75FDA2929B17EFULL);
static_assert(xxh64(std::string_view("a"), 0ULL) == 0xD24EC4F1A98C6E5BULL);
static_assert(xxh64(std::string_view("abc"), 0ULL) == 0x44BC2CF5AD770999ULL);
static_assert(xxh64(std::string_view("hello world"), 0ULL) == 0x45AB6734B21E6968ULL);
static_assert(typeIdFromName("cyngine.Transform") != kInvalidTypeId);
static_assert(typeIdFromName("cyngine.Transform") != typeIdFromName("cyngine.Camera"));

void testXxh64Vectors(test::TestContext& ctx) {
    // Official XXH64 test vectors.
    CYKIVE_CHECK_EQ(ctx, xxh64("", 0, 0ULL), 0xEF46DB3751D8E999ULL);
    CYKIVE_CHECK_EQ(ctx, xxh64("", 0, 0x9E3779B1ULL), 0xAC75FDA2929B17EFULL);
    CYKIVE_CHECK_EQ(ctx, xxh64("a", 1, 0ULL), 0xD24EC4F1A98C6E5BULL);
    CYKIVE_CHECK_EQ(ctx, xxh64("abc", 3, 0ULL), 0x44BC2CF5AD770999ULL);
    CYKIVE_CHECK_EQ(ctx, xxh64("hello world", 11, 0ULL), 0x45AB6734B21E6968ULL);

    // Long string (> 32 bytes) to exercise the 4-lane stripe loop + mergeRound.
    const std::string longText =
        "The quick brown fox jumps over the lazy dog. CyKive deterministic XXH64 test payload!";
    const uint64_t hConstexpr = xxh64(std::string_view(longText), 0ULL);
    const uint64_t hRuntime = xxh64(longText.data(), longText.size(), 0ULL);
    CYKIVE_CHECK_EQ(ctx, hConstexpr, hRuntime);

    // Streaming parity across varied chunk sizes and lengths 0..300.
    std::vector<uint8_t> buf(300);
    for (size_t i = 0; i < buf.size(); ++i) {
        buf[i] = static_cast<uint8_t>((i * 131U + 17U) & 0xFFU);
    }

    const std::array<size_t, 7> chunkSizes = {1, 3, 7, 15, 31, 32, 64};
    const std::array<uint64_t, 2> seeds = {0ULL, 0x9E3779B1ULL};

    for (uint64_t seed : seeds) {
        for (size_t len : {size_t(0), size_t(1), size_t(4), size_t(14), size_t(31),
                           size_t(32), size_t(33), size_t(63), size_t(64), size_t(101),
                           size_t(222), size_t(300)}) {
            const uint64_t expected = xxh64(buf.data(), len, seed);
            const uint64_t expectedSv = xxh64(
                std::string_view(reinterpret_cast<const char*>(buf.data()), len), seed);
            CYKIVE_CHECK_EQ(ctx, expected, expectedSv);

            for (size_t chunk : chunkSizes) {
                Xxh64Stream stream(seed);
                size_t offset = 0;
                while (offset < len) {
                    const size_t n = (len - offset < chunk) ? (len - offset) : chunk;
                    stream.update(buf.data() + offset, n);
                    offset += n;
                }
                CYKIVE_CHECK_EQ(ctx, stream.digest(), expected);
            }
        }
    }
}

void testEndianAndNaN(test::TestContext& ctx) {
    uint8_t b2[2]{};
    storeLe16(b2, 0x1234U);
    CYKIVE_CHECK_EQ(ctx, b2[0], uint8_t(0x34));
    CYKIVE_CHECK_EQ(ctx, b2[1], uint8_t(0x12));
    CYKIVE_CHECK_EQ(ctx, loadLe16(b2), uint16_t(0x1234U));

    uint8_t b4[4]{};
    storeLe32(b4, 0x12345678U);
    CYKIVE_CHECK_EQ(ctx, b4[0], uint8_t(0x78));
    CYKIVE_CHECK_EQ(ctx, b4[3], uint8_t(0x12));
    CYKIVE_CHECK_EQ(ctx, loadLe32(b4), uint32_t(0x12345678U));

    uint8_t b8[8]{};
    storeLe64(b8, 0x0123456789ABCDEFULL);
    CYKIVE_CHECK_EQ(ctx, b8[0], uint8_t(0xEF));
    CYKIVE_CHECK_EQ(ctx, b8[7], uint8_t(0x01));
    CYKIVE_CHECK_EQ(ctx, loadLe64(b8), uint64_t(0x0123456789ABCDEFULL));

    // ZigZag round-trip.
    const std::array<int64_t, 7> samples = {
        0, -1, 1, -2, 2, (std::numeric_limits<int64_t>::min)(), (std::numeric_limits<int64_t>::max)()
    };
    for (int64_t v : samples) {
        CYKIVE_CHECK_EQ(ctx, zigzagDecode(zigzagEncode(v)), v);
    }

    // Canonical NaN normalization.
    const float negPayloadNanF = std::bit_cast<float>(0xFFC01234U);
    CYKIVE_CHECK(ctx, std::isnan(negPayloadNanF));
    CYKIVE_CHECK_EQ(ctx, floatToLeBits(negPayloadNanF, true), kCanonicalNaN32Bits);

    const double negPayloadNanD = std::bit_cast<double>(0xFFF8000012345678ULL);
    CYKIVE_CHECK(ctx, std::isnan(negPayloadNanD));
    CYKIVE_CHECK_EQ(ctx, doubleToLeBits(negPayloadNanD, true), kCanonicalNaN64Bits);
}

void testStatusAndLimits(test::TestContext& ctx) {
    FieldPath path;
    {
        FieldPathScope s0(path, "world");
        FieldPathScope s1(path, "entities");
        FieldPathScope s2(path, size_t(42));
        FieldPathScope s3(path, "transform");
        FieldPathScope s4(path, "pos");
        CYKIVE_CHECK_EQ(ctx, path.format(), std::string("world.entities[42].transform.pos"));
        const Status err = Status::error(ErrorCode::TypeMismatch, "expected Fixed64", path);
        CYKIVE_CHECK(ctx, !err.isOk());
        CYKIVE_CHECK_EQ(ctx, err.path, std::string("world.entities[42].transform.pos"));
        CYKIVE_CHECK(ctx, err.toString().find("world.entities[42].transform.pos") != std::string::npos);
    }
    CYKIVE_CHECK(ctx, path.empty());

    Result<int> okRes(42);
    CYKIVE_CHECK(ctx, okRes.isOk());
    CYKIVE_CHECK_EQ(ctx, okRes.value(), 42);

    Result<int> errRes(Status::error(ErrorCode::UnexpectedEof, "eof"));
    CYKIVE_CHECK(ctx, !errRes.isOk());
    CYKIVE_CHECK_EQ(ctx, errRes.status().code, ErrorCode::UnexpectedEof);

    AllocationBudget budget(1024);
    CYKIVE_CHECK(ctx, budget.tryReserve(512).isOk());
    CYKIVE_CHECK(ctx, budget.tryReserve(512).isOk());
    CYKIVE_CHECK_EQ(ctx, budget.tryReserve(1).code, ErrorCode::AllocationLimitExceeded);

    uint64_t mulOut = 0;
    CYKIVE_CHECK(ctx, !AllocationBudget::multiplyChecked(
        (std::numeric_limits<uint64_t>::max)() / 2 + 2, 2, mulOut));
    CYKIVE_CHECK(ctx, AllocationBudget::multiplyChecked(1024, 64, mulOut));
    CYKIVE_CHECK_EQ(ctx, mulOut, uint64_t(65536));
}

void testArena(test::TestContext& ctx) {
    alignas(64) std::array<uint8_t, 512> backing{};
    Arena fixed(backing.data(), backing.size());
    CYKIVE_CHECK(ctx, fixed.isFixedMode());
    CYKIVE_CHECK_EQ(ctx, fixed.heapAllocations(), size_t(0));

    auto* a = fixed.create<uint32_t>(0xDEADBEEFU);
    CYKIVE_CHECK(ctx, a != nullptr);
    CYKIVE_CHECK_EQ(ctx, *a, uint32_t(0xDEADBEEFU));

    void* aligned32 = fixed.allocate(64, 32);
    CYKIVE_CHECK(ctx, aligned32 != nullptr);
    CYKIVE_CHECK_EQ(ctx, reinterpret_cast<uintptr_t>(aligned32) % 32, uintptr_t(0));

    const std::string_view copied = fixed.copyString("CyKiveArena");
    CYKIVE_CHECK_EQ(ctx, copied, std::string_view("CyKiveArena"));
    CYKIVE_CHECK_EQ(ctx, fixed.heapAllocations(), size_t(0));

    // Overflow must cleanly return nullptr without touching heap.
    CYKIVE_CHECK(ctx, fixed.allocate(1024, 8) == nullptr);
    CYKIVE_CHECK_EQ(ctx, fixed.heapAllocations(), size_t(0));

    fixed.reset();
    CYKIVE_CHECK_EQ(ctx, fixed.bytesUsed(), size_t(0));
    CYKIVE_CHECK(ctx, fixed.allocate(256, 16) != nullptr);

    // Growable arena reuses blocks across reset().
    Arena growable(128);
    CYKIVE_CHECK(ctx, growable.allocate(100, 8) != nullptr);
    CYKIVE_CHECK(ctx, growable.allocate(100, 8) != nullptr);
    const size_t allocsBeforeReset = growable.heapAllocations();
    CYKIVE_CHECK(ctx, allocsBeforeReset >= 2);
    growable.reset();
    CYKIVE_CHECK(ctx, growable.allocate(100, 8) != nullptr);
    CYKIVE_CHECK(ctx, growable.allocate(100, 8) != nullptr);
    CYKIVE_CHECK_EQ(ctx, growable.heapAllocations(), allocsBeforeReset);
}

void testCpuAndSimdParity(test::TestContext& ctx) {
    const CpuFeatures features = detectCpuFeatures();
    const SimdBackend backend = activeSimdBackend();
    CYKIVE_CHECK(ctx, !simdBackendName(backend).empty());
    (void)features;

    for (size_t size : {size_t(0), size_t(1), size_t(15), size_t(31), size_t(32),
                        size_t(63), size_t(64), size_t(127), size_t(1025), size_t(4099)}) {
        std::vector<uint8_t> src(size);
        for (size_t i = 0; i < size; ++i) {
            src[i] = static_cast<uint8_t>((i * 37U + 11U) & 0xFFU);
        }
        std::vector<uint8_t> dstDispatched(size, 0xAA);
        std::vector<uint8_t> dstScalar(size, 0x55);

        bulkCopyBytes(dstDispatched.data(), src.data(), size);
        bulkCopyBytesScalar(dstScalar.data(), src.data(), size);
        CYKIVE_CHECK(ctx, dstDispatched == src);
        CYKIVE_CHECK(ctx, dstScalar == src);

#if defined(CYKIVE_HAS_AVX2_TU)
        if (features.avx2) {
            std::vector<uint8_t> dstAvx2(size, 0x33);
            bulkCopyBytesAvx2(dstAvx2.data(), src.data(), size);
            CYKIVE_CHECK(ctx, dstAvx2 == src);
        }
#endif
    }
}

} // namespace

int main() {
    cykive::test::TestContext ctx;
    testXxh64Vectors(ctx);
    testEndianAndNaN(ctx);
    testStatusAndLimits(ctx);
    testArena(ctx);
    testCpuAndSimdParity(ctx);
    return ctx.summary("Contracts");
}
