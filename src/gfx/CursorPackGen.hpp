#pragma once
#include "../core/Types.hpp"
#include <string>
#include <vector>

namespace lequ {

struct GeneratedCursorPaths {
    std::wstring arrow;
    std::wstring hand;
    std::wstring ibeam;
    std::wstring wait;
    std::wstring appStarting;
    std::wstring sizeNS;
    std::wstring sizeWE;
    std::wstring sizeNWSE;
    std::wstring sizeNESW;
    std::wstring sizeAll;
};

// Generates crisp 32x32 translucent macOS-inspired Liquid Glass .cur files in %LOCALAPPDATA%\LequOS\cursors
bool GenerateGlassCursorPack(const ThemePreset& theme, GeneratedCursorPaths& outPaths);

} // namespace lequ
