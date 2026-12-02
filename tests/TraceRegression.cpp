#include "cykive/CyKive.h"
#include "cykive/net/SnapshotHistory.h"
#include "TestHarness.h"

#include <map>
#include <fstream>
#include <set>
#include <thread>

#if CYKIVE_TRACE_ENABLED
#include <CyInsightLib/Trace.hpp>
#endif

struct TraceItem {
    uint32_t value = 0;
};

namespace cykive {
template <> struct TypeSchema<TraceItem> {
    static constexpr std::string_view kTypeName = "test.TraceItem";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("value", &TraceItem::value); }
};
} // namespace cykive

namespace {
bool exerciseLibrary() {
    TraceItem original{42};
    auto& registry = cykive::TypeRegistry::global();
    const auto& type = registry.registerType<TraceItem>();
    if (!cykive::TypeRegistry::getField(type, &original, "value") ||
        !cykive::TypeRegistry::setField(type, &original, "value", cykive::DynamicValue(uint64_t(43))) ||
        !cykive::TypeRegistry::getFieldById(type, &original, 1) ||
        !cykive::TypeRegistry::setFieldById(type, &original, 1, cykive::DynamicValue(uint64_t(42))) ||
        original.value != 42) return false;
    cykive::WriteOptions options;
    options.embedSchema = true;
    auto binary = cykive::BinaryWriter::writeDocument(original, options);
    if (!binary) return false;
    auto restored = cykive::BinaryReader::readDocument<TraceItem>(binary.value());
    if (!restored || restored.value().value != original.value) return false;
    auto text = cykive::JsonWriter::writeToString(original);
    if (!text || !cykive::JsonReader::readFromString<TraceItem>(text.value())) return false;
    auto dynamic = cykive::DynamicDocument::readFromBytes(binary.value());
    if (!dynamic || !dynamic.value().writeToBytes()) return false;
    if (!cykive::DynamicDocument::diff(dynamic.value(), dynamic.value()).empty()) return false;
    auto patch = cykive::DeltaCodec::encodeDelta(TraceItem{}, original);
    TraceItem patched;
    if (!patch || !cykive::DeltaCodec::applyDeltaBytes(patched, patch.value()) || patched.value != 42) return false;
    cykive::net::Snapshot<TraceItem> snapshot{{1, original}};
    cykive::BitWriter writer;
    if (!cykive::net::encodeSnapshot(1, snapshot, nullptr, 0, writer)) return false;
    cykive::net::SnapshotHistory<TraceItem> history(2);
    if (!cykive::net::decodeSnapshotBytes<TraceItem>(writer.buffer(), history)) return false;
    cykive::MigrationRegistry migrations;
    if (!migrations.validate()) return false;
    auto invalid = cykive::BinaryReader::readDocument<TraceItem>({});
    if (invalid) return false;
    auto error = cykive::Status::error(cykive::ErrorCode::InvalidArgument, "trace regression error");
    return error.code == cykive::ErrorCode::InvalidArgument;
}

#if CYKIVE_TRACE_ENABLED
struct Verify final : cyi::TraceVisitor {
    std::map<uint64_t, std::string> sites;
    std::set<std::string> scopes;
    bool errorLogged = false;
    bool bytesRecorded = false;
    void Site(const cyi::SiteInfo& site) override { sites[site.id] = site.name; }
    void Event(const cyi::TraceEvent& event) override {
        if (event.kind == cyi::Kind::Scope) scopes.insert(sites[event.site]);
        if (event.kind == cyi::Kind::Log && event.text == "trace regression error") errorLogged = true;
        if (event.kind == cyi::Kind::Value && sites[event.site] == "CyKive.Binary.WriteBytes") {
            bytesRecorded = event.value.AsUnsigned() > cykive::kFileHeaderSize;
        }
    }
};
#endif
} // namespace

int main(int argc, char** argv) {
    cykive::test::TestContext ctx;
    if (argc == 3 && std::string_view(argv[1]) == "--make-input") {
        cykive::WriteOptions options;
        options.embedSchema = true;
        auto bytes = cykive::BinaryWriter::writeDocument(TraceItem{42}, options);
        if (!bytes) return 1;
        std::ofstream file(argv[2], std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.value().data()),
            static_cast<std::streamsize>(bytes.value().size()));
        file.close();
        return file.fail() ? 1 : 0;
    }
#if CYKIVE_TRACE_ENABLED
    if (argc == 3 && std::string_view(argv[1]) == "--check-cli") {
        Verify verify;
        cyi::TraceSummary summary;
        std::string error;
        CYKIVE_CHECK(ctx, cyi::ReadTrace(argv[2], verify, summary, error, false));
        CYKIVE_CHECK(ctx, summary.complete && summary.dropped == 0);
        CYKIVE_CHECK(ctx, verify.scopes.count("CyKive.CLI.Command") != 0);
        CYKIVE_CHECK(ctx, verify.scopes.count("CyKive.Dynamic.Read") != 0);
        return ctx.summary("TraceCLI");
    }
    cyi::Session session;
    cyi::Config config;
    config.file = "cykive-trace-regression.cytrace";
    config.background_thread = false;
    std::string error;
    if (!session.Start(config, error)) {
        std::cerr << error << '\n';
        return 1;
    }
    bool completed = false;
    std::thread worker([&] {
        CYI_THREAD_NAME("CyKive.TraceTests");
        completed = exerciseLibrary();
    });
    worker.join();
    session.Pump();
    session.Stop();
    CYKIVE_CHECK(ctx, completed);
    CYKIVE_CHECK(ctx, session.Read().error.empty());
    Verify verify;
    cyi::TraceSummary summary;
    CYKIVE_CHECK(ctx, cyi::ReadTrace(config.file, verify, summary, error, false));
    CYKIVE_CHECK(ctx, summary.complete && summary.dropped == 0 && summary.oversized == 0);
    for (const char* scope : {"CyKive.Binary.Write", "CyKive.Binary.Read", "CyKive.JSON.Write",
             "CyKive.JSON.Read", "CyKive.Dynamic.Read", "CyKive.Dynamic.Write", "CyKive.Dynamic.Diff",
             "CyKive.Delta.Write", "CyKive.Delta.Apply", "CyKive.Snapshot.Encode",
             "CyKive.Snapshot.Decode", "CyKive.Migration.Validate", "CyKive.Reflection.Register",
             "CyKive.Reflection.Get", "CyKive.Reflection.Set", "CyKive.Reflection.GetById",
             "CyKive.Reflection.SetById"}) {
        CYKIVE_CHECK(ctx, verify.scopes.count(scope) != 0);
    }
    CYKIVE_CHECK(ctx, verify.errorLogged && verify.bytesRecorded);
#else
    int evaluations = 0;
    CYKIVE_TRACE_SCOPE((++evaluations, "disabled"));
    CYKIVE_TRACE_VALUE(nonexistentMetric, ++evaluations);
    CYKIVE_TRACE_ERROR((++evaluations, "disabled"));
    CYKIVE_CHECK_EQ(ctx, evaluations, 0);
    CYKIVE_CHECK(ctx, exerciseLibrary());
#endif
    return ctx.summary("TraceRegression");
}
