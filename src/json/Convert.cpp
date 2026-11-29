#include "cykive/json/Convert.h"

#include "cykive/core/Endian.h"

#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace cykive {

namespace {

JsonValue dynamicNodeToJson(const DynamicNode& node) {
    JsonObject env;
    env["wt"] = JsonValue(static_cast<uint64_t>(node.wireType));
    if (node.valueKindHint != ValueKind::Null) {
        env["vk"] = JsonValue(static_cast<uint64_t>(node.valueKindHint));
    }

    switch (node.wireType) {
        case WireType::Null:
            env["v"] = JsonValue(nullptr);
            break;
        case WireType::VarIntUnsigned:
            env["v"] = JsonValue(std::get<uint64_t>(node.payload));
            break;
        case WireType::VarIntSigned:
            env["v"] = JsonValue(std::get<int64_t>(node.payload));
            break;
        case WireType::Fixed32:
            env["v"] = JsonValue(static_cast<double>(std::get<float>(node.payload)));
            env["bits"] = JsonValue(static_cast<uint64_t>(floatToLeBits(std::get<float>(node.payload), true)));
            break;
        case WireType::Fixed64:
            env["v"] = JsonValue(std::get<double>(node.payload));
            env["bits"] = JsonValue(doubleToLeBits(std::get<double>(node.payload), true));
            break;
        case WireType::Bytes: {
            const auto& bytes = std::get<std::vector<uint8_t>>(node.payload);
            std::string_view asText(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            // A std::string holding ill-formed UTF-8 cannot be a JSON string: fall back to base64
            // (lossless, and the "vk" hint still records that it was a string).
            if (node.valueKindHint == ValueKind::String && isValidUtf8(asText)) {
                env["v"] = JsonValue(std::string(asText));
                env["encoding"] = JsonValue("utf8");
            } else {
                env["v"] = JsonValue(encodeBase64(bytes.data(), bytes.size()));
                env["encoding"] = JsonValue("base64");
            }
            break;
        }
        case WireType::Struct: {
            const auto& sd = std::get<DynamicStructData>(node.payload);
            env["typeId"] = JsonValue(sd.typeId);
            if (!sd.typeName.empty()) env["typeName"] = JsonValue(sd.typeName);
            env["version"] = JsonValue(static_cast<uint64_t>(sd.schemaVersion));
            JsonArray fieldsArr;
            fieldsArr.reserve(sd.fields.size());
            for (const auto& f : sd.fields) {
                JsonObject fo;
                fo["id"] = JsonValue(static_cast<uint64_t>(f.id));
                fo["name"] = JsonValue(f.name);
                fo["value"] = dynamicNodeToJson(*f.value);
                fieldsArr.push_back(JsonValue(std::move(fo)));
            }
            env["fields"] = JsonValue(std::move(fieldsArr));
            break;
        }
        case WireType::Sequence: {
            const auto& seq = std::get<DynamicSequenceData>(node.payload);
            env["elemWt"] = JsonValue(static_cast<uint64_t>(seq.elemWireType));
            JsonArray arr;
            arr.reserve(seq.elements.size());
            for (const auto& e : seq.elements) {
                arr.push_back(dynamicNodeToJson(*e));
            }
            env["elements"] = JsonValue(std::move(arr));
            break;
        }
        case WireType::BulkPodArray: {
            const auto& bp = std::get<DynamicBulkPodData>(node.payload);
            env["kind"] = JsonValue(static_cast<uint64_t>(bp.kind));
            env["count"] = JsonValue(bp.count);
            env["rawBase64"] = JsonValue(encodeBase64(bp.rawLittleEndianBytes.data(), bp.rawLittleEndianBytes.size()));
            break;
        }
        case WireType::Map: {
            const auto& md = std::get<DynamicMapData>(node.payload);
            env["keyWt"] = JsonValue(static_cast<uint64_t>(md.keyWireType));
            env["valWt"] = JsonValue(static_cast<uint64_t>(md.valWireType));
            JsonArray arr;
            arr.reserve(md.entries.size());
            for (const auto& kv : md.entries) {
                JsonObject entry;
                entry["k"] = dynamicNodeToJson(*kv.key);
                entry["v"] = dynamicNodeToJson(*kv.value);
                arr.push_back(JsonValue(std::move(entry)));
            }
            env["entries"] = JsonValue(std::move(arr));
            break;
        }
        case WireType::Optional: {
            const auto& od = std::get<DynamicOptionalData>(node.payload);
            env["hasValue"] = JsonValue(od.hasValue);
            if (od.hasValue && od.value) {
                env["innerWt"] = JsonValue(static_cast<uint64_t>(od.innerWireType));
                env["v"] = dynamicNodeToJson(*od.value);
            }
            break;
        }
        case WireType::Variant: {
            const auto& vd = std::get<DynamicVariantData>(node.payload);
            env["concreteTypeId"] = JsonValue(vd.concreteTypeId);
            if (!vd.concreteTypeName.empty()) env["concreteTypeName"] = JsonValue(vd.concreteTypeName);
            if (vd.concreteTypeId != kInvalidTypeId && vd.value) {
                env["innerWt"] = JsonValue(static_cast<uint64_t>(vd.innerWireType));
                env["v"] = dynamicNodeToJson(*vd.value);
            }
            break;
        }
    }
    return JsonValue(std::move(env));
}

Status parseWireType(const JsonObject& obj, std::string_view key, WireType& out) {
    auto it = obj.find(key);
    if (it == obj.end()) {
        return Status::error(ErrorCode::InvalidFormat, "Missing '" + std::string(key) + "' in Dynamic JSON");
    }
    auto r = it->second.toUInt64();
    if (!r || r.value() > 255ULL || !isValidWireType(static_cast<uint8_t>(r.value()))) {
        return Status::error(ErrorCode::InvalidFormat, "Invalid '" + std::string(key) + "' WireType in Dynamic JSON");
    }
    out = static_cast<WireType>(r.value());
    return Status::ok();
}

// Optional unsigned member: absent -> unchanged, present but not a valid uint64 -> InvalidFormat.
Status parseOptionalU64(const JsonObject& obj, std::string_view key, uint64_t& out) {
    auto it = obj.find(key);
    if (it == obj.end()) {
        return Status::ok();
    }
    auto r = it->second.toUInt64();
    if (!r) {
        return Status::error(ErrorCode::InvalidFormat, "Invalid '" + std::string(key) + "' in Dynamic JSON");
    }
    out = r.value();
    return Status::ok();
}

// A child node must use exactly the wire type its container declares; otherwise the emitted
// binary would be decoded by typed readers with the wrong layout.
Status checkChildWireType(const DynamicNode& child, WireType declared, const char* what) {
    if (child.wireType != declared) {
        return Status::error(
            ErrorCode::InvalidFormat,
            std::string("Dynamic JSON ") + what + " wire type does not match the declared wire type");
    }
    return Status::ok();
}

Result<std::shared_ptr<DynamicNode>> jsonToDynamicNode(
    const JsonValue& jv,
    uint32_t depth,
    const ReadLimits& limits,
    AllocationBudget& budget) {
    if (depth > limits.maxDepth) {
        return Status::error(ErrorCode::DepthLimitExceeded, "Dynamic JSON nesting depth exceeded");
    }
    Status bSt = budget.tryReserve(sizeof(DynamicNode));
    if (!bSt) return bSt;

    const auto* obj = jv.asObject();
    if (obj == nullptr) {
        return Status::error(ErrorCode::InvalidFormat, "Expected object for DynamicNode JSON");
    }
    auto wtIt = obj->find("wt");
    if (wtIt == obj->end()) {
        return Status::error(ErrorCode::InvalidFormat, "Missing 'wt' in DynamicNode JSON");
    }
    auto wtRes = wtIt->second.toUInt64();
    if (!wtRes || wtRes.value() > 255ULL || !isValidWireType(static_cast<uint8_t>(wtRes.value()))) {
        return Status::error(ErrorCode::InvalidFormat, "Invalid WireType in DynamicNode JSON");
    }

    auto node = std::make_shared<DynamicNode>();
    node->wireType = static_cast<WireType>(wtRes.value());
    if (auto vkIt = obj->find("vk"); vkIt != obj->end()) {
        auto vkRes = vkIt->second.toUInt64();
        if (!vkRes || vkRes.value() > 255ULL || !isValidValueKind(static_cast<uint8_t>(vkRes.value()))) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid ValueKind in DynamicNode JSON");
        }
        node->valueKindHint = static_cast<ValueKind>(vkRes.value());
        if (!isValueKindCompatible(node->valueKindHint, node->wireType)) {
            return Status::error(ErrorCode::InvalidFormat, "ValueKind 'vk' is inconsistent with 'wt' in DynamicNode JSON");
        }
    }

    switch (node->wireType) {
        case WireType::Null:
            node->payload = std::monostate{};
            return node;
        case WireType::VarIntUnsigned: {
            auto it = obj->find("v");
            if (it == obj->end()) return Status::error(ErrorCode::InvalidFormat, "Missing 'v'");
            auto r = it->second.toUInt64();
            if (!r) return r.status();
            node->payload = r.value();
            return node;
        }
        case WireType::VarIntSigned: {
            auto it = obj->find("v");
            if (it == obj->end()) return Status::error(ErrorCode::InvalidFormat, "Missing 'v'");
            auto r = it->second.toInt64();
            if (!r) return r.status();
            node->payload = r.value();
            return node;
        }
        case WireType::Fixed32: {
            if (auto bIt = obj->find("bits"); bIt != obj->end()) {
                auto r = bIt->second.toUInt64();
                if (!r || r.value() > 0xFFFFFFFFULL) {
                    return Status::error(ErrorCode::InvalidFormat, "Fixed32 bits out of u32 range");
                }
                const float fromBits = leBitsToFloat(static_cast<uint32_t>(r.value()));
                if (auto vIt = obj->find("v"); vIt != obj->end()) {
                    // "v" is informational when "bits" is present, but it must not contradict it.
                    bool consistent = false;
                    if (vIt->second.isNull()) {
                        consistent = !std::isfinite(fromBits);
                    } else if (auto d = vIt->second.toDouble(); d && !vIt->second.integerLiteralOverflow) {
                        consistent = std::isfinite(fromBits) && static_cast<double>(fromBits) == d.value();
                    }
                    if (!consistent) {
                        return Status::error(ErrorCode::InvalidFormat, "Fixed32 'v' does not match 'bits'");
                    }
                }
                node->payload = fromBits;
                return node;
            }
            auto it = obj->find("v");
            if (it == obj->end()) return Status::error(ErrorCode::InvalidFormat, "Missing 'v'");
            auto r = it->second.toDouble();
            if (!r) return r.status();
            float fVal = 0.0f;
            if (!checkedDoubleToFloat(r.value(), fVal)) {
                return Status::error(ErrorCode::TypeMismatch, "Fixed32 value overflows float32");
            }
            node->payload = fVal;
            return node;
        }
        case WireType::Fixed64: {
            if (auto bIt = obj->find("bits"); bIt != obj->end()) {
                auto r = bIt->second.toUInt64();
                if (!r) return Status::error(ErrorCode::InvalidFormat, "Fixed64 bits is not a u64");
                const double fromBits = leBitsToDouble(r.value());
                if (auto vIt = obj->find("v"); vIt != obj->end()) {
                    bool consistent = false;
                    if (vIt->second.isNull()) {
                        consistent = !std::isfinite(fromBits);
                    } else if (auto d = vIt->second.toDouble(); d && !vIt->second.integerLiteralOverflow) {
                        consistent = std::isfinite(fromBits) && fromBits == d.value();
                    }
                    if (!consistent) {
                        return Status::error(ErrorCode::InvalidFormat, "Fixed64 'v' does not match 'bits'");
                    }
                }
                node->payload = fromBits;
                return node;
            }
            auto it = obj->find("v");
            if (it == obj->end()) return Status::error(ErrorCode::InvalidFormat, "Missing 'v'");
            auto r = it->second.toDouble();
            if (!r) return r.status();
            node->payload = r.value();
            return node;
        }
        case WireType::Bytes: {
            auto it = obj->find("v");
            if (it == obj->end() || !it->second.isString()) {
                return Status::error(ErrorCode::InvalidFormat, "Missing string 'v' in Bytes node");
            }
            const std::string& s = *it->second.asString();
            bool isUtf8 = false;
            if (auto encIt = obj->find("encoding"); encIt != obj->end()) {
                const std::string* enc = encIt->second.asString();
                if (enc == nullptr || (*enc != "utf8" && *enc != "base64")) {
                    return Status::error(ErrorCode::InvalidFormat, "Invalid Bytes 'encoding' in Dynamic JSON");
                }
                isUtf8 = (*enc == "utf8");
            }
            if (isUtf8) {
                if (s.size() > limits.maxStringBytes) {
                    return Status::error(ErrorCode::LimitExceeded, "Dynamic JSON string exceeds maxStringBytes");
                }
                bSt = budget.tryReserve(s.size());
                if (!bSt) return bSt;
                node->payload = std::vector<uint8_t>(s.begin(), s.end());
            } else {
                auto dec = decodeBase64(s);
                if (!dec) return dec.status();
                if (dec.value().size() > limits.maxStringBytes) {
                    return Status::error(ErrorCode::LimitExceeded, "Dynamic JSON bytes exceed maxStringBytes");
                }
                bSt = budget.tryReserve(dec.value().size());
                if (!bSt) return bSt;
                node->payload = std::move(dec.value());
            }
            return node;
        }
        case WireType::Struct: {
            DynamicStructData sd;
            Status idSt = parseOptionalU64(*obj, "typeId", sd.typeId);
            if (!idSt) return idSt;
            if (auto it = obj->find("typeName"); it != obj->end() && it->second.isString()) {
                sd.typeName = *it->second.asString();
            }
            if (auto it = obj->find("version"); it != obj->end()) {
                auto r = it->second.toUInt64();
                if (!r || r.value() > 0xFFFFFFFFULL) {
                    return Status::error(ErrorCode::InvalidFormat, "Invalid Struct version in Dynamic JSON");
                }
                sd.schemaVersion = static_cast<SchemaVersion>(r.value());
            }
            auto fIt = obj->find("fields");
            if (fIt == obj->end() || !fIt->second.isArray()) {
                return Status::error(ErrorCode::InvalidFormat, "Missing 'fields' in DynamicStruct JSON");
            }
            const auto& fieldsArr = *fIt->second.asArray();
            if (fieldsArr.size() > limits.maxStructFields) {
                return Status::error(ErrorCode::LimitExceeded, "DynamicStruct JSON field count exceeds limit");
            }
            std::vector<bool> seenIds(65536, false);
            for (const auto& fVal : fieldsArr) {
                const auto* fo = fVal.asObject();
                if (fo == nullptr) return Status::error(ErrorCode::InvalidFormat, "Invalid field object");
                auto idIt = fo->find("id");
                auto valIt = fo->find("value");
                if (idIt == fo->end() || valIt == fo->end()) {
                    return Status::error(ErrorCode::InvalidFormat, "Missing field id or value");
                }
                auto idRes = idIt->second.toUInt64();
                if (!idRes || idRes.value() == 0 || idRes.value() > 65535ULL) {
                    return Status::error(ErrorCode::InvalidFormat, "FieldId out of [1, 65535] range");
                }
                if (seenIds[static_cast<size_t>(idRes.value())]) {
                    return Status::error(ErrorCode::InvalidFormat, "Duplicate FieldId in DynamicStruct JSON");
                }
                seenIds[static_cast<size_t>(idRes.value())] = true;
                std::string fname;
                if (auto nIt = fo->find("name"); nIt != fo->end() && nIt->second.isString()) {
                    fname = *nIt->second.asString();
                }
                bSt = budget.tryReserve(sizeof(DynamicField) + fname.size());
                if (!bSt) return bSt;
                auto child = jsonToDynamicNode(valIt->second, depth + 1, limits, budget);
                if (!child) return child.status();
                sd.fields.push_back(DynamicField{
                    static_cast<FieldId>(idRes.value()), std::move(fname), child.value()});
            }
            node->payload = std::move(sd);
            return node;
        }
        case WireType::Sequence: {
            DynamicSequenceData seq;
            auto ewIt = obj->find("elemWt");
            auto elIt = obj->find("elements");
            if (ewIt == obj->end() || elIt == obj->end() || !elIt->second.isArray()) {
                return Status::error(ErrorCode::InvalidFormat, "Invalid Sequence in Dynamic JSON");
            }
            Status ewSt = parseWireType(*obj, "elemWt", seq.elemWireType);
            if (!ewSt) return ewSt;
            const auto& elems = *elIt->second.asArray();
            if (elems.size() > limits.maxSequenceElements) {
                return Status::error(ErrorCode::LimitExceeded, "DynamicSequence JSON exceeds maxSequenceElements");
            }
            for (const auto& e : elems) {
                auto child = jsonToDynamicNode(e, depth + 1, limits, budget);
                if (!child) return child.status();
                Status wSt = checkChildWireType(*child.value(), seq.elemWireType, "sequence element");
                if (!wSt) return wSt;
                seq.elements.push_back(child.value());
            }
            node->payload = std::move(seq);
            return node;
        }
        case WireType::BulkPodArray: {
            DynamicBulkPodData bp;
            auto kIt = obj->find("kind");
            auto cIt = obj->find("count");
            auto rIt = obj->find("rawBase64");
            if (kIt == obj->end() || cIt == obj->end() || rIt == obj->end() || !rIt->second.isString()) {
                return Status::error(ErrorCode::InvalidFormat, "Invalid BulkPodArray in Dynamic JSON");
            }
            auto kRes = kIt->second.toUInt64();
            auto cRes = cIt->second.toUInt64();
            if (!kRes || !cRes || kRes.value() > 255ULL ||
                !isValidBulkPodKind(static_cast<uint8_t>(kRes.value()))) {
                return Status::error(ErrorCode::InvalidFormat, "Invalid BulkPod metadata");
            }
            if (cRes.value() > limits.maxSequenceElements) {
                return Status::error(ErrorCode::LimitExceeded, "DynamicBulkPod count exceeds maxSequenceElements");
            }
            bp.kind = static_cast<BulkPodKind>(kRes.value());
            bp.count = cRes.value();
            uint64_t expectedBytes = 0;
            if (!AllocationBudget::multiplyChecked(bp.count, bulkPodElementSize(bp.kind), expectedBytes)) {
                return Status::error(ErrorCode::LimitExceeded, "DynamicBulkPod byte size overflow");
            }
            bSt = budget.tryReserve(expectedBytes);
            if (!bSt) return bSt;
            auto dec = decodeBase64(*rIt->second.asString());
            if (!dec) return dec.status();
            if (dec.value().size() != expectedBytes) {
                return Status::error(
                    ErrorCode::InvalidFormat,
                    "DynamicBulkPod rawBase64 byte length does not match count * elementSize");
            }
            bp.rawLittleEndianBytes = std::move(dec.value());
            node->payload = std::move(bp);
            return node;
        }
        case WireType::Map: {
            DynamicMapData md;
            auto kwIt = obj->find("keyWt");
            auto vwIt = obj->find("valWt");
            auto enIt = obj->find("entries");
            if (kwIt == obj->end() || vwIt == obj->end() || enIt == obj->end() || !enIt->second.isArray()) {
                return Status::error(ErrorCode::InvalidFormat, "Invalid Map in Dynamic JSON");
            }
            auto kwRes = kwIt->second.toUInt64();
            auto vwRes = vwIt->second.toUInt64();
            if (!kwRes || !vwRes || kwRes.value() > 255ULL || vwRes.value() > 255ULL ||
                !isValidWireType(static_cast<uint8_t>(kwRes.value())) ||
                !isValidWireType(static_cast<uint8_t>(vwRes.value()))) {
                return Status::error(ErrorCode::InvalidFormat, "Invalid Map WireTypes");
            }
            md.keyWireType = static_cast<WireType>(kwRes.value());
            md.valWireType = static_cast<WireType>(vwRes.value());
            const auto& entriesArr = *enIt->second.asArray();
            if (entriesArr.size() > limits.maxSequenceElements) {
                return Status::error(ErrorCode::LimitExceeded, "DynamicMap JSON exceeds maxSequenceElements");
            }
            for (const auto& entryVal : entriesArr) {
                const auto* eo = entryVal.asObject();
                if (eo == nullptr) return Status::error(ErrorCode::InvalidFormat, "Invalid map entry");
                auto kIt = eo->find("k");
                auto vIt = eo->find("v");
                if (kIt == eo->end() || vIt == eo->end()) {
                    return Status::error(ErrorCode::InvalidFormat, "Missing k/v in map entry");
                }
                bSt = budget.tryReserve(sizeof(DynamicMapEntry));
                if (!bSt) return bSt;
                auto kn = jsonToDynamicNode(kIt->second, depth + 1, limits, budget);
                if (!kn) return kn.status();
                auto vn = jsonToDynamicNode(vIt->second, depth + 1, limits, budget);
                if (!vn) return vn.status();
                Status wSt = checkChildWireType(*kn.value(), md.keyWireType, "map key");
                if (!wSt) return wSt;
                wSt = checkChildWireType(*vn.value(), md.valWireType, "map value");
                if (!wSt) return wSt;
                md.entries.push_back(DynamicMapEntry{kn.value(), vn.value()});
            }
            node->payload = std::move(md);
            return node;
        }
        case WireType::Optional: {
            DynamicOptionalData od;
            if (auto hIt = obj->find("hasValue"); hIt != obj->end()) {
                if (!hIt->second.isBool()) {
                    return Status::error(ErrorCode::InvalidFormat, "Optional 'hasValue' must be a bool");
                }
                od.hasValue = std::get<bool>(hIt->second.data);
            }
            if (od.hasValue) {
                auto iwIt = obj->find("innerWt");
                auto vIt = obj->find("v");
                if (iwIt == obj->end() || vIt == obj->end()) {
                    return Status::error(ErrorCode::InvalidFormat, "Invalid Optional in Dynamic JSON");
                }
                auto iwRes = iwIt->second.toUInt64();
                if (!iwRes || iwRes.value() > 255ULL ||
                    !isValidWireType(static_cast<uint8_t>(iwRes.value()))) {
                    return Status::error(ErrorCode::InvalidFormat, "Invalid innerWt in Optional");
                }
                od.innerWireType = static_cast<WireType>(iwRes.value());
                auto child = jsonToDynamicNode(vIt->second, depth + 1, limits, budget);
                if (!child) return child.status();
                Status wSt = checkChildWireType(*child.value(), od.innerWireType, "optional value");
                if (!wSt) return wSt;
                od.value = child.value();
            }
            node->payload = std::move(od);
            return node;
        }
        case WireType::Variant: {
            DynamicVariantData vd;
            Status cidSt = parseOptionalU64(*obj, "concreteTypeId", vd.concreteTypeId);
            if (!cidSt) return cidSt;
            if (auto cnIt = obj->find("concreteTypeName"); cnIt != obj->end() && cnIt->second.isString()) {
                vd.concreteTypeName = *cnIt->second.asString();
            }
            if (vd.concreteTypeId != kInvalidTypeId) {
                auto iwIt = obj->find("innerWt");
                auto vIt = obj->find("v");
                if (iwIt == obj->end() || vIt == obj->end()) {
                    return Status::error(ErrorCode::InvalidFormat, "Invalid Variant in Dynamic JSON");
                }
                auto iwRes = iwIt->second.toUInt64();
                if (!iwRes || iwRes.value() > 255ULL ||
                    !isValidWireType(static_cast<uint8_t>(iwRes.value()))) {
                    return Status::error(ErrorCode::InvalidFormat, "Invalid innerWt in Variant");
                }
                vd.innerWireType = static_cast<WireType>(iwRes.value());
                auto child = jsonToDynamicNode(vIt->second, depth + 1, limits, budget);
                if (!child) return child.status();
                Status wSt = checkChildWireType(*child.value(), vd.innerWireType, "variant value");
                if (!wSt) return wSt;
                vd.value = child.value();
            }
            node->payload = std::move(vd);
            return node;
        }
    }
    return Status::error(ErrorCode::InvalidFormat, "Unsupported WireType in Dynamic JSON");
}

} // namespace

Result<JsonValue> dynamicDocumentToJsonValue(const DynamicDocument& doc) {
    if (!doc.root) {
        return Status::error(ErrorCode::InvalidArgument, "DynamicDocument has null root");
    }
    JsonObject top;
    top["__cykiveFormat"] = JsonValue(static_cast<uint64_t>(kWireFormatVersion));
    top["rootTypeId"] = JsonValue(doc.header.rootTypeId);
    top["rootSchemaVersion"] = JsonValue(static_cast<uint64_t>(doc.header.rootSchemaVersion));
    if (!doc.schema.empty()) {
        const std::vector<uint8_t> schemaBytes = doc.schema.encode();
        top["schemaTableBase64"] = JsonValue(encodeBase64(schemaBytes.data(), schemaBytes.size()));
    }
    top["root"] = dynamicNodeToJson(*doc.root);
    return JsonValue(std::move(top));
}

Result<DynamicDocument> jsonValueToDynamicDocument(
    const JsonValue& json,
    const ReadLimits& limits) {
    const auto* obj = json.asObject();
    if (obj == nullptr) {
        return Status::error(ErrorCode::InvalidFormat, "Expected root JSON object for DynamicDocument");
    }
    auto rootIt = obj->find("root");
    if (rootIt == obj->end()) {
        return Status::error(ErrorCode::InvalidFormat, "Missing 'root' in DynamicDocument JSON");
    }

    DynamicDocument doc;
    Status st = parseOptionalU64(*obj, "rootTypeId", doc.header.rootTypeId);
    if (!st) return st;
    if (auto verIt = obj->find("rootSchemaVersion"); verIt != obj->end()) {
        auto r = verIt->second.toUInt64();
        if (!r || !checkedNarrowUnsigned<SchemaVersion>(r.value(), doc.header.rootSchemaVersion)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid 'rootSchemaVersion' in DynamicDocument JSON");
        }
    }
    if (auto stIt = obj->find("schemaTableBase64"); stIt != obj->end()) {
        if (!stIt->second.isString()) {
            return Status::error(ErrorCode::InvalidFormat, "'schemaTableBase64' must be a string");
        }
        auto dec = decodeBase64(*stIt->second.asString());
        if (!dec) return dec.status();
        auto schemaRes = SchemaTable::decode(dec.value(), limits);
        if (!schemaRes) return schemaRes.status();
        doc.schema = std::move(schemaRes.value());
    }

    AllocationBudget budget(limits.maxTotalAllocationBytes);
    auto rootNode = jsonToDynamicNode(rootIt->second, 0, limits, budget);
    if (!rootNode) return rootNode.status();
    if (rootNode.value()->wireType != WireType::Struct) {
        return Status::error(ErrorCode::InvalidFormat, "DynamicDocument JSON root must be a Struct node");
    }
    doc.root = rootNode.value();
    return doc;
}

Result<std::string> convertDynamicBinaryToJson(
    std::span<const uint8_t> binaryBytes,
    const ReadOptions& readOpts,
    const JsonWriteOptions& jsonOpts) {
    auto docRes = DynamicDocument::readFromBytes(binaryBytes, readOpts);
    if (!docRes) return docRes.status();
    auto jvRes = dynamicDocumentToJsonValue(docRes.value());
    if (!jvRes) return jvRes.status();
    return JsonWriter::formatJson(jvRes.value(), jsonOpts);
}

Result<std::vector<uint8_t>> convertDynamicJsonToBinary(
    std::string_view jsonText,
    const JsonReadOptions& jsonOpts,
    const WriteOptions& writeOpts) {
    auto jvRes = JsonReader::parseJson(jsonText, jsonOpts);
    if (!jvRes) return jvRes.status();
    auto docRes = jsonValueToDynamicDocument(jvRes.value(), jsonOpts.limits);
    if (!docRes) return docRes.status();
    return docRes.value().writeToBytes(writeOpts);
}

} // namespace cykive
