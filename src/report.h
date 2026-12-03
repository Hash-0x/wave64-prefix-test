#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace wave_report {

enum class NativeStatus { skipped, error, pass, fail };

inline const char* StatusName(NativeStatus status) {
    switch (status) {
        case NativeStatus::skipped: return "skipped";
        case NativeStatus::error:   return "error";
        case NativeStatus::pass:    return "pass";
        case NativeStatus::fail:    return "fail";
    }
    return "error";
}

inline void JsonString(std::ostream& out, std::string_view value) {
    static constexpr char hex[] = "0123456789abcdef";
    out << '"';
    for (unsigned char ch : value) {
        if (ch == '"' || ch == '\\') out << '\\' << static_cast<char>(ch);
        else if (ch < 0x20) out << "\\u00" << hex[ch >> 4] << hex[ch & 0xF];
        else out << static_cast<char>(ch);
    }
    out << '"';
}

inline const char* JsonBool(bool value) { return value ? "true" : "false"; }

struct Report {
    std::string adapter;
    std::string driverVersion;
    uint32_t vendorId = 0;
    uint32_t deviceId = 0;
    bool software = false;
    bool waveOps = false;
    uint32_t laneMin = 0;
    uint32_t laneMax = 0;
    uint32_t shaderModel = 0;  // 0x66 = 6.6; 0 = unavailable.
    size_t emulatedMismatches = 0;
    size_t debugErrors = 0;
    int exitCode = 0;
    NativeStatus nativeStatus = NativeStatus::skipped;
    std::string nativeReason;
    bool nativeMatchesLogical = false;
};

inline void WriteJson(std::ostream& out, const Report& r) {
    out << "{\n  \"schema_version\": 1,\n"
           "  \"adapter\": {\n    \"name\": ";
    JsonString(out, r.adapter);
    out << ",\n    \"driver_version\": ";
    if (r.driverVersion.empty()) out << "null";
    else JsonString(out, r.driverVersion);
    out << ",\n    \"vendor_id\": " << r.vendorId
        << ",\n    \"device_id\": " << r.deviceId
        << ",\n    \"software\": " << JsonBool(r.software)
        << ",\n    \"wave_ops\": " << JsonBool(r.waveOps)
        << ",\n    \"wave_lane_min\": " << r.laneMin
        << ",\n    \"wave_lane_max\": " << r.laneMax
        << ",\n    \"shader_model\": ";
    if (r.shaderModel == 0) out << "null";
    else JsonString(out, std::to_string(r.shaderModel >> 4) + "." +
                         std::to_string(r.shaderModel & 0xF));

    const bool nativeRan = r.nativeStatus == NativeStatus::pass || r.nativeStatus == NativeStatus::fail;
    out << "\n  },\n  \"emulated\": {\n    \"status\": \""
        << (r.emulatedMismatches == 0 ? "pass" : "fail")
        << "\",\n    \"mismatches\": " << r.emulatedMismatches
        << "\n  },\n  \"native_wave64\": {\n    \"status\": \"" << StatusName(r.nativeStatus)
        << "\",\n    \"reason\": ";
    if (r.nativeReason.empty()) out << "null";
    else JsonString(out, r.nativeReason);
    out << ",\n    \"matches_logical_reference\": ";
    if (nativeRan) out << JsonBool(r.nativeMatchesLogical);
    else out << "null";
    out << ",\n    \"hardware_reference_match\": ";
    if (nativeRan && !r.software)
        out << JsonBool(r.nativeStatus == NativeStatus::pass && r.nativeMatchesLogical);
    else
        out << "null";
    out << "\n  },\n  \"debug_errors\": " << r.debugErrors
        << ",\n  \"exit_code\": " << r.exitCode << "\n}\n";
}

inline void WriteFile(const std::filesystem::path& path, const Report& report) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("No se pudo abrir el archivo de --report.");
    WriteJson(out, report);
    out.close();
    if (!out) throw std::runtime_error("No se pudo guardar el archivo de --report.");
}

}  // namespace wave_report
