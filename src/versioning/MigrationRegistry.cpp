#include "cykive/versioning/MigrationRegistry.h"

#include <algorithm>
#include <queue>
#include <set>
#include <unordered_set>

namespace cykive {

Status MigrationRegistry::registerEdge(TypeId typeId, MigrationEdge edge) {
    auto& edges = edgesByType_[typeId];
    for (auto& existing : edges) {
        if (existing.fromVersion == edge.fromVersion && existing.toVersion == edge.toVersion) {
            existing = std::move(edge);
            return Status::ok();
        }
    }
    edges.push_back(std::move(edge));
    return Status::ok();
}

void MigrationRegistry::setJsonDecoder(
    TypeId typeId,
    SchemaVersion fromVersion,
    std::function<Status(JsonReader&, const void*, std::shared_ptr<void>&)> decoder) {
    auto it = edgesByType_.find(typeId);
    if (it == edgesByType_.end()) {
        return;
    }
    for (auto& e : it->second) {
        if (e.fromVersion == fromVersion) {
            e.decodeJsonFrom = decoder;
        }
    }
}

bool MigrationRegistry::hasMigrationsFor(TypeId typeId) const {
    auto it = edgesByType_.find(typeId);
    return it != edgesByType_.end() && !it->second.empty();
}

Status MigrationRegistry::validate() const {
    CYKIVE_TRACE_SCOPE("CyKive.Migration.Validate");
    for (const auto& [typeId, edges] : edgesByType_) {
        if (edges.empty()) {
            continue;
        }
        // Build adjacency map and collect all versions.
        std::map<SchemaVersion, std::vector<SchemaVersion>> adj;
        std::set<SchemaVersion> versions;
        for (const auto& e : edges) {
            if (e.fromVersion == e.toVersion) {
                return Status::error(
                    ErrorCode::MigrationCycleDetected,
                    "Self-loop migration detected");
            }
            adj[e.fromVersion].push_back(e.toVersion);
            versions.insert(e.fromVersion);
            versions.insert(e.toVersion);
        }

        // Cycle detection via 3-color DFS (0 = unvisited, 1 = visiting, 2 = done).
        std::map<SchemaVersion, int> color;
        for (SchemaVersion v : versions) {
            color[v] = 0;
        }

        std::function<bool(SchemaVersion)> hasCycle = [&](SchemaVersion u) -> bool {
            color[u] = 1;
            auto it = adj.find(u);
            if (it != adj.end()) {
                for (SchemaVersion nxt : it->second) {
                    if (color[nxt] == 1) {
                        return true;
                    }
                    if (color[nxt] == 0 && hasCycle(nxt)) {
                        return true;
                    }
                }
            }
            color[u] = 2;
            return false;
        };

        for (SchemaVersion v : versions) {
            if (color[v] == 0 && hasCycle(v)) {
                return Status::error(
                    ErrorCode::MigrationCycleDetected,
                    "Cycle detected in MigrationRegistry graph");
            }
        }

        // Gap detection: every registered version smaller than the maximum version must be able
        // to reach the maximum version along registered edges.
        const SchemaVersion maxVer = *versions.rbegin();
        for (SchemaVersion v : versions) {
            if (v == maxVer) {
                continue;
            }
            auto chain = findChain(typeId, v, maxVer);
            if (!chain) {
                return Status::error(
                    ErrorCode::MigrationGapDetected,
                    "Gap in migration chain from v" + std::to_string(v) +
                        " to v" + std::to_string(maxVer));
            }
        }
    }
    return Status::ok();
}

Result<std::vector<const MigrationEdge*>> MigrationRegistry::findChain(
    TypeId typeId,
    SchemaVersion fromVersion,
    SchemaVersion toVersion) const {
    auto it = edgesByType_.find(typeId);
    if (it == edgesByType_.end()) {
        return Status::error(ErrorCode::MigrationNotFound, "No migrations registered for TypeId");
    }
    const auto& edges = it->second;

    // BFS for shortest cycle-free path fromVersion -> toVersion.
    std::queue<SchemaVersion> q;
    std::map<SchemaVersion, const MigrationEdge*> parentEdge;
    std::set<SchemaVersion> visited;

    q.push(fromVersion);
    visited.insert(fromVersion);

    bool found = false;
    while (!q.empty()) {
        const SchemaVersion cur = q.front();
        q.pop();
        if (cur == toVersion) {
            found = true;
            break;
        }
        for (const auto& edge : edges) {
            if (edge.fromVersion == cur && visited.find(edge.toVersion) == visited.end()) {
                visited.insert(edge.toVersion);
                parentEdge[edge.toVersion] = &edge;
                q.push(edge.toVersion);
            }
        }
    }

    if (!found) {
        return Status::error(
            ErrorCode::MigrationNotFound,
            "No migration chain found from v" + std::to_string(fromVersion) +
                " to v" + std::to_string(toVersion));
    }

    std::vector<const MigrationEdge*> chain;
    SchemaVersion cur = toVersion;
    while (cur != fromVersion) {
        const MigrationEdge* edge = parentEdge[cur];
        chain.push_back(edge);
        cur = edge->fromVersion;
    }
    std::reverse(chain.begin(), chain.end());
    return chain;
}

Status MigrationRegistry::executeBinaryMigration(
    TypeId typeId,
    SchemaVersion fromVersion,
    SchemaVersion toVersion,
    BinaryReader& reader,
    std::span<const uint8_t> bodySlice,
    void* outTarget) const {
    CYKIVE_TRACE_SCOPE("CyKive.Migration.Binary");
    auto chainRes = findChain(typeId, fromVersion, toVersion);
    if (!chainRes) {
        return chainRes.status();
    }
    const auto& chain = chainRes.value();
    if (chain.empty()) {
        return Status::error(ErrorCode::MigrationNotFound, "Empty migration chain");
    }

    std::shared_ptr<void> currentObj;
    Status st = chain[0]->decodeBinaryFrom(reader, bodySlice, currentObj);
    if (!st) {
        return st;
    }

    for (const MigrationEdge* edge : chain) {
        std::shared_ptr<void> nextObj;
        st = edge->migrateStep(currentObj.get(), nextObj);
        if (!st) {
            return st;
        }
        currentObj = std::move(nextObj);
    }

    return chain.back()->assignToTarget(currentObj, outTarget);
}

Status MigrationRegistry::executeJsonMigration(
    TypeId typeId,
    SchemaVersion fromVersion,
    SchemaVersion toVersion,
    JsonReader& reader,
    const void* jsonValuePtr,
    void* outTarget) const {
    CYKIVE_TRACE_SCOPE("CyKive.Migration.JSON");
    auto chainRes = findChain(typeId, fromVersion, toVersion);
    if (!chainRes) {
        return chainRes.status();
    }
    const auto& chain = chainRes.value();
    if (chain.empty()) {
        return Status::error(ErrorCode::MigrationNotFound, "Empty migration chain");
    }
    if (!chain[0]->decodeJsonFrom) {
        return Status::error(
            ErrorCode::MigrationNotFound,
            "JSON decoder not attached for historical version v" + std::to_string(fromVersion));
    }

    std::shared_ptr<void> currentObj;
    Status st = chain[0]->decodeJsonFrom(reader, jsonValuePtr, currentObj);
    if (!st) {
        return st;
    }

    for (const MigrationEdge* edge : chain) {
        std::shared_ptr<void> nextObj;
        st = edge->migrateStep(currentObj.get(), nextObj);
        if (!st) {
            return st;
        }
        currentObj = std::move(nextObj);
    }

    return chain.back()->assignToTarget(currentObj, outTarget);
}

} // namespace cykive
