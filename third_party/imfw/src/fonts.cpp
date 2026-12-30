#include "fonts.h"

#include <filesystem>
#include <string>
#include <system_error>

namespace imfw::detail {

namespace {

constexpr const char* kDefaultUiFont   = "C:\\Windows\\Fonts\\segoeui.ttf";
constexpr const char* kDefaultCjkFont  = "C:\\Windows\\Fonts\\msyh.ttc";
constexpr const char* kHeadingFont     = "C:\\Windows\\Fonts\\seguisb.ttf";
constexpr const char* kHeadingCjkFont  = "C:\\Windows\\Fonts\\msyhbd.ttc";
constexpr const char* kDefaultMonoFont = "C:\\Windows\\Fonts\\consola.ttf";

std::filesystem::path Utf8ToPath(std::string_view utf8) {
    return std::filesystem::path(
        std::u8string_view(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

bool FileExistsUtf8(std::string_view utf8) {
    std::error_code ec;
    return !utf8.empty() && std::filesystem::exists(Utf8ToPath(utf8), ec) && !ec;
}

std::string ResolvePath(std::string_view overridePath, const char* fallback) {
    return overridePath.empty() ? std::string(fallback) : std::string(overridePath);
}

bool TryMergeCjk(ImGuiIO& io, const std::string& cjkPath, float sizePx) {
    if (!FileExistsUtf8(cjkPath)) {
        return false;
    }
    ImFontConfig mergeCfg{};
    mergeCfg.MergeMode = true;
    return io.Fonts->AddFontFromFileTTF(cjkPath.c_str(), sizePx, &mergeCfg) != nullptr;
}

} // namespace

LoadedFonts LoadWindowsFonts(ImGuiIO& io, float baseFontSizePx, std::string_view cjkFontPath,
                             std::string_view monoFontPath) {
    LoadedFonts result{};
    io.Fonts->Clear();

    const float       sizePx   = baseFontSizePx > 4.0f ? baseFontSizePx : 16.0f;
    const std::string cjkPath  = ResolvePath(cjkFontPath, kDefaultCjkFont);
    const std::string monoPath = ResolvePath(monoFontPath, kDefaultMonoFont);

    if (FileExistsUtf8(kDefaultUiFont)) {
        if (ImFont* base = io.Fonts->AddFontFromFileTTF(kDefaultUiFont, sizePx); base != nullptr) {
            TryMergeCjk(io, cjkPath, sizePx);
            result.ui = base;
        }
    }

    if (result.ui == nullptr && FileExistsUtf8(cjkPath)) {
        result.ui = io.Fonts->AddFontFromFileTTF(cjkPath.c_str(), sizePx);
    }

    if (result.ui == nullptr) {
        result.ui = io.Fonts->AddFontDefault();
    }

    if (FileExistsUtf8(monoPath)) {
        if (ImFont* mono = io.Fonts->AddFontFromFileTTF(monoPath.c_str(), sizePx); mono != nullptr) {
            TryMergeCjk(io, cjkPath, sizePx);
            result.mono = mono;
        }
    }

    if (FileExistsUtf8(kHeadingFont)) {
        if (ImFont* heading = io.Fonts->AddFontFromFileTTF(kHeadingFont, sizePx); heading != nullptr) {
            // 用户指定了中文字体时沿用它，否则优先微软雅黑粗体。
            if (!cjkFontPath.empty() || !TryMergeCjk(io, kHeadingCjkFont, sizePx)) {
                TryMergeCjk(io, cjkPath, sizePx);
            }
            result.heading = heading;
        }
    }

    if (result.mono == nullptr) {
        result.mono = result.ui;
    }

    return result;
}

} // namespace imfw::detail
