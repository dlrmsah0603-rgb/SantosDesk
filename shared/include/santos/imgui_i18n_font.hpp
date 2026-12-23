#pragma once

#include "santos/i18n.hpp"

#include <imgui.h>
#include <windows.h>

namespace santos::i18n {

enum class ImGuiFontGroup : uint8_t {
    Latin = 0,
    Cyrillic,
    Korean,
    Japanese,
    ChineseSimplified,
    ChineseTraditional
};

inline ImGuiFontGroup FontGroupForLanguage(UiLanguage lang) noexcept {
    switch (lang) {
        case UiLanguage::Ko:   return ImGuiFontGroup::Korean;
        case UiLanguage::Ja:   return ImGuiFontGroup::Japanese;
        case UiLanguage::ZhCn: return ImGuiFontGroup::ChineseSimplified;
        case UiLanguage::ZhTw: return ImGuiFontGroup::ChineseTraditional;
        case UiLanguage::Ru:   return ImGuiFontGroup::Cyrillic;
        default:               return ImGuiFontGroup::Latin;
    }
}

// Loads a single Windows system font matching the active language's glyph group
// so VRAM and atlas build time stay small while supporting all 13 GTA V languages.
inline void LoadImGuiFontForLanguage(ImGuiIO& io, UiLanguage lang, float sizePx) {
    io.Fonts->Clear();

    static const ImWchar kLatinExtRanges[] = {
        0x0020, 0x024F, // Basic Latin + Latin-1 Supplement + Latin Extended-A/B (FR/DE/IT/ES/PT/PL)
        0x2000, 0x206F, // General Punctuation
        0x23FB, 0x23FE, // Power symbols
        0,
    };

    const ImGuiFontGroup group = FontGroupForLanguage(lang);
    const char* const* candidates = nullptr;
    size_t count = 0;
    const ImWchar* ranges = nullptr;

    static const char* kKoFonts[] = {
        "C:\\Windows\\Fonts\\malgun.ttf",
        "C:\\Windows\\Fonts\\malgunbd.ttf",
        "C:\\Windows\\Fonts\\gulim.ttc"
    };
    static const char* kJaFonts[] = {
        "C:\\Windows\\Fonts\\meiryo.ttc",
        "C:\\Windows\\Fonts\\YuGothM.ttc",
        "C:\\Windows\\Fonts\\msgothic.ttc"
    };
    static const char* kZhCnFonts[] = {
        "C:\\Windows\\Fonts\\msyh.ttc",
        "C:\\Windows\\Fonts\\simhei.ttf"
    };
    static const char* kZhTwFonts[] = {
        "C:\\Windows\\Fonts\\msjh.ttc",
        "C:\\Windows\\Fonts\\mingliu.ttc"
    };
    static const char* kLatinFonts[] = {
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "C:\\Windows\\Fonts\\arial.ttf"
    };

    switch (group) {
        case ImGuiFontGroup::Korean:
            candidates = kKoFonts;
            count = sizeof(kKoFonts) / sizeof(kKoFonts[0]);
            ranges = io.Fonts->GetGlyphRangesKorean();
            break;
        case ImGuiFontGroup::Japanese:
            candidates = kJaFonts;
            count = sizeof(kJaFonts) / sizeof(kJaFonts[0]);
            ranges = io.Fonts->GetGlyphRangesJapanese();
            break;
        case ImGuiFontGroup::ChineseSimplified:
            candidates = kZhCnFonts;
            count = sizeof(kZhCnFonts) / sizeof(kZhCnFonts[0]);
            ranges = io.Fonts->GetGlyphRangesChineseSimplifiedCommon();
            break;
        case ImGuiFontGroup::ChineseTraditional:
            candidates = kZhTwFonts;
            count = sizeof(kZhTwFonts) / sizeof(kZhTwFonts[0]);
            ranges = io.Fonts->GetGlyphRangesChineseFull();
            break;
        case ImGuiFontGroup::Cyrillic:
            candidates = kLatinFonts;
            count = sizeof(kLatinFonts) / sizeof(kLatinFonts[0]);
            ranges = io.Fonts->GetGlyphRangesCyrillic();
            break;
        case ImGuiFontGroup::Latin:
        default:
            candidates = kLatinFonts;
            count = sizeof(kLatinFonts) / sizeof(kLatinFonts[0]);
            ranges = kLatinExtRanges;
            break;
    }

    for (size_t i = 0; i < count; ++i) {
        if (GetFileAttributesA(candidates[i]) != INVALID_FILE_ATTRIBUTES) {
            if (io.Fonts->AddFontFromFileTTF(candidates[i], sizePx, nullptr, ranges)) {
                return;
            }
        }
    }
    io.Fonts->AddFontDefault();
}

} // namespace santos::i18n
