#pragma once

#include <windows.h>

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace santos {

class PatternScanner {
public:
    struct ByteMask {
        uint8_t value = 0;
        bool    wildcard = false;
    };

    static std::vector<ByteMask> ParseIdaPattern(std::string_view pattern) {
        std::vector<ByteMask> result;
        size_t i = 0;
        while (i < pattern.size()) {
            while (i < pattern.size() && (pattern[i] == ' ' || pattern[i] == '\t')) {
                ++i;
            }
            if (i >= pattern.size()) break;

            if (pattern[i] == '?') {
                result.push_back({0, true});
                while (i < pattern.size() && pattern[i] == '?') {
                    ++i;
                }
                continue;
            }

            if (i + 1 < pattern.size()) {
                const auto hi = HexValue(pattern[i]);
                const auto lo = HexValue(pattern[i + 1]);
                if (hi.has_value() && lo.has_value()) {
                    result.push_back({static_cast<uint8_t>((*hi << 4) | *lo), false});
                    i += 2;
                    continue;
                }
            }
            // Malformed token: abort cleanly
            return {};
        }
        return result;
    }

    static uint8_t* FindPatternInRange(uint8_t* start, size_t size, std::string_view idaPattern) {
        if (!start || size == 0) return nullptr;
        const auto bytes = ParseIdaPattern(idaPattern);
        if (bytes.empty() || bytes.size() > size) return nullptr;

        const size_t limit = size - bytes.size();
        for (size_t i = 0; i <= limit; ++i) {
            bool matched = true;
            for (size_t j = 0; j < bytes.size(); ++j) {
                if (!bytes[j].wildcard && start[i + j] != bytes[j].value) {
                    matched = false;
                    break;
                }
            }
            if (matched) {
                return start + i;
            }
        }
        return nullptr;
    }

    static uint8_t* FindPattern(HMODULE module, std::string_view idaPattern) {
        if (!module) {
            module = GetModuleHandleW(nullptr);
        }
        if (!module) return nullptr;

        auto* base = reinterpret_cast<uint8_t*>(module);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;

        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;

        // Prefer executable .text section first for speed and accuracy
        const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
        for (WORD s = 0; s < nt->FileHeader.NumberOfSections; ++s, ++section) {
            if ((section->Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0 &&
                section->Misc.VirtualSize > 0) {
                uint8_t* hit = FindPatternInRange(
                    base + section->VirtualAddress,
                    section->Misc.VirtualSize,
                    idaPattern);
                if (hit) return hit;
            }
        }

        return FindPatternInRange(base, nt->OptionalHeader.SizeOfImage, idaPattern);
    }

    // Resolves RIP-relative displacement: instruction + dispOffset + 4 + *(int32_t*)(instruction + dispOffset)
    static uint8_t* ResolveRipRelative(uint8_t* instruction, size_t dispOffset, size_t instrLen) {
        if (!instruction) return nullptr;
        const int32_t rel = *reinterpret_cast<const int32_t*>(instruction + dispOffset);
        return instruction + instrLen + rel;
    }

private:
    static std::optional<uint8_t> HexValue(char c) {
        if (c >= '0' && c <= '9') return static_cast<uint8_t>(c - '0');
        if (c >= 'a' && c <= 'f') return static_cast<uint8_t>(10 + (c - 'a'));
        if (c >= 'A' && c <= 'F') return static_cast<uint8_t>(10 + (c - 'A'));
        return std::nullopt;
    }
};

} // namespace santos
