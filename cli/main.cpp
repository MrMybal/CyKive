#include "cykive/CyKive.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#if CYKIVE_TRACE_ENABLED
#include <CyInsightLib/CyInsight.hpp>
#endif

namespace {

using namespace cykive;

Result<std::vector<uint8_t>> readFileBytes(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) {
        return Status::error(ErrorCode::IoError, "Unable to open file for reading: " + path);
    }
    const std::streamsize sz = ifs.tellg();
    if (sz < 0) {
        return Status::error(ErrorCode::IoError, "Unable to determine file size: " + path);
    }
    ifs.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    if (sz > 0 && !ifs.read(reinterpret_cast<char*>(buf.data()), sz)) {
        return Status::error(ErrorCode::IoError, "Failed to read file bytes: " + path);
    }
    return buf;
}

Status writeFileBytes(const std::string& path, const void* data, size_t size) {
    if (size > (static_cast<size_t>((std::numeric_limits<std::streamsize>::max)()))) {
        return Status::error(ErrorCode::IoError, "Output too large to write: " + path);
    }
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        return Status::error(ErrorCode::IoError, "Unable to open file for writing: " + path);
    }
    if (size > 0 && !ofs.write(static_cast<const char*>(data), static_cast<std::streamsize>(size))) {
        return Status::error(ErrorCode::IoError, "Failed to write file bytes: " + path);
    }
    // Buffered bytes only reach the disk on flush/close; a full disk or I/O error shows up here.
    if (!ofs.flush()) {
        return Status::error(ErrorCode::IoError, "Failed to flush file (disk full or I/O error): " + path);
    }
    ofs.close();
    if (ofs.fail()) {
        return Status::error(ErrorCode::IoError, "Failed to close file (disk full or I/O error): " + path);
    }
    return Status::ok();
}

Status writeStdout(const std::string& text) {
    std::cout.write(text.data(), static_cast<std::streamsize>(text.size()));
    std::cout.flush();
    if (!std::cout) {
        return Status::error(ErrorCode::IoError, "Failed to write to standard output");
    }
    return Status::ok();
}

void printUsage() {
    std::cout
        << "cykive_cli - CyKive binary/JSON inspection and conversion tool\n"
        << "Usage:\n"
        << "  cykive_cli inspect <file.cykive>\n"
        << "  cykive_cli validate <file.cykive>\n"
        << "  cykive_cli to-json <in.cykive> [out.json]\n"
        << "  cykive_cli to-bin <in.json> <out.cykive>\n"
        << "  cykive_cli diff <a.cykive> <b.cykive>\n";
#if CYKIVE_TRACE_ENABLED
    std::cout << "  Prefix a command with --trace <file.cytrace> to record CyKive diagnostics.\n";
#endif
}

int runCommand(int argc, char** argv) {
    if (argc < 3) {
        printUsage();
        return 2;
    }

    const std::string_view cmd(argv[1]);
    if (cmd == "inspect") {
        auto bytes = readFileBytes(argv[2]);
        if (!bytes) {
            std::cerr << bytes.status().toString() << "\n";
            return 2;
        }
        auto doc = DynamicDocument::readFromBytes(bytes.value());
        if (!doc) {
            std::cerr << doc.status().toString() << "\n";
            return 2;
        }
        Status st = writeStdout(doc.value().dumpSummary());
        if (!st) {
            std::cerr << st.toString() << "\n";
            return 2;
        }
        return 0;
    }

    if (cmd == "validate") {
        auto bytes = readFileBytes(argv[2]);
        if (!bytes) {
            std::cerr << bytes.status().toString() << "\n";
            return 2;
        }
        auto doc = DynamicDocument::readFromBytes(bytes.value());
        if (!doc) {
            std::cerr << "INVALID: " << doc.status().toString() << "\n";
            return 1;
        }
        std::cout << "VALID (version=" << doc.value().header.rootSchemaVersion
                  << ", payloadBytes=" << doc.value().header.payloadSize << ")\n";
        return 0;
    }

    if (cmd == "to-json") {
        auto bytes = readFileBytes(argv[2]);
        if (!bytes) {
            std::cerr << bytes.status().toString() << "\n";
            return 2;
        }
        auto jsonRes = convertDynamicBinaryToJson(bytes.value());
        if (!jsonRes) {
            std::cerr << jsonRes.status().toString() << "\n";
            return 2;
        }
        if (argc >= 4) {
            Status st = writeFileBytes(argv[3], jsonRes.value().data(), jsonRes.value().size());
            if (!st) {
                std::cerr << st.toString() << "\n";
                return 2;
            }
        } else {
            Status st = writeStdout(jsonRes.value());
            if (!st) {
                std::cerr << st.toString() << "\n";
                return 2;
            }
        }
        return 0;
    }

    if (cmd == "to-bin") {
        if (argc < 4) {
            printUsage();
            return 2;
        }
        auto bytes = readFileBytes(argv[2]);
        if (!bytes) {
            std::cerr << bytes.status().toString() << "\n";
            return 2;
        }
        std::string_view jsonText(reinterpret_cast<const char*>(bytes.value().data()), bytes.value().size());
        auto binRes = convertDynamicJsonToBinary(jsonText);
        if (!binRes) {
            std::cerr << binRes.status().toString() << "\n";
            return 2;
        }
        Status st = writeFileBytes(argv[3], binRes.value().data(), binRes.value().size());
        if (!st) {
            std::cerr << st.toString() << "\n";
            return 2;
        }
        return 0;
    }

    if (cmd == "diff") {
        if (argc < 4) {
            printUsage();
            return 2;
        }
        auto aBytes = readFileBytes(argv[2]);
        auto bBytes = readFileBytes(argv[3]);
        if (!aBytes) {
            std::cerr << aBytes.status().toString() << "\n";
            return 2;
        }
        if (!bBytes) {
            std::cerr << bBytes.status().toString() << "\n";
            return 2;
        }
        auto docA = DynamicDocument::readFromBytes(aBytes.value());
        auto docB = DynamicDocument::readFromBytes(bBytes.value());
        if (!docA) {
            std::cerr << docA.status().toString() << "\n";
            return 2;
        }
        if (!docB) {
            std::cerr << docB.status().toString() << "\n";
            return 2;
        }
        const auto diffs = DynamicDocument::diff(docA.value(), docB.value());
        if (diffs.empty()) {
            std::cout << "No semantic differences.\n";
            return 0;
        }
        for (const auto& d : diffs) {
            const char* tag = (d.kind == DiffEntry::Kind::Added)     ? "+"
                              : (d.kind == DiffEntry::Kind::Removed) ? "-"
                                                                     : "~";
            std::cout << tag << " " << d.path;
            if (d.kind == DiffEntry::Kind::Modified) {
                std::cout << ": " << d.oldValue << " -> " << d.newValue;
            } else if (d.kind == DiffEntry::Kind::Added) {
                std::cout << ": " << d.newValue;
            } else {
                std::cout << ": " << d.oldValue;
            }
            std::cout << "\n";
        }
        return 1;
    }

    printUsage();
    return 2;
}

} // namespace

int main(int argc, char** argv) {
#if CYKIVE_TRACE_ENABLED
    if (argc > 1 && std::string_view(argv[1]) == "--trace") {
        if (argc < 4) {
            printUsage();
            return 2;
        }
        cyi::Session session;
        cyi::Config config;
        config.file = argv[2];
        std::string error;
        if (!session.Start(config, error)) {
            std::cerr << "Unable to start tracing: " << error << "; continuing command.\n";
        }
        int result = 0;
        {
            CYI_THREAD_NAME("CyKive.CLI");
            CYKIVE_TRACE_SCOPE("CyKive.CLI.Command");
            result = runCommand(argc - 2, argv + 2);
        }
        session.Stop();
        return result;
    }
#endif
    return runCommand(argc, argv);
}
