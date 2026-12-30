#pragma once

// 多语言：框架内置文字与业务文字共用一张按语言划分的键值表。仅限 UI 线程使用。

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace imfw {

using StringTable = std::map<std::string, std::string, std::less<>>;

struct LanguageInfo {
    std::string code;        // 如 "zh-CN"
    std::string displayName; // 语言菜单中显示的名称
};

class Localization {
public:
    static constexpr std::string_view kFallbackLanguage = "zh-CN";

    Localization(); // 预置 zh-CN 与 en-US 的框架文字，当前语言 zh-CN

    // 注册语言或向已有语言合并文字（同名键覆盖）。
    void AddLanguage(std::string_view code, std::string_view displayName, const StringTable& strings);
    // 读取 UTF-8 的 "键=值" 文件；支持 # 注释与 \n 转义。文件打不开返回 false。
    bool LoadLanguageFile(std::string_view code, std::string_view displayName,
                          const std::filesystem::path& path);

    bool SetLanguage(std::string_view code); // 未注册的语言返回 false

    [[nodiscard]] const std::string&        Language() const noexcept;
    [[nodiscard]] std::vector<LanguageInfo> Languages() const;
    // 当前语言或文字表每次变化时递增，供缓存标题的对象判断是否刷新。
    [[nodiscard]] std::uint64_t Revision() const noexcept;

    // 依次查当前语言、回退语言，都没有则原样返回 key。返回指针请当帧使用，不要长期持有。
    [[nodiscard]] const char* Tr(const char* key) const noexcept;

private:
    struct Language_ {
        std::string displayName;
        StringTable strings;
    };

    std::map<std::string, Language_, std::less<>> languages_;
    std::string                                   current_{kFallbackLanguage};
    std::uint64_t                                 revision_ = 1;
};

// 框架与控件使用的全局实例（与 ActiveTokens 同级）。
[[nodiscard]] Localization& ActiveLocalization();
[[nodiscard]] const char*   Tr(const char* key) noexcept;

} // namespace imfw
