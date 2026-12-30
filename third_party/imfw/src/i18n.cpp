#include "imfw/i18n.h"

#include <array>
#include <fstream>

namespace imfw {

namespace {

struct BuiltinText {
    const char* key;
    const char* zh;
    const char* en;
};

// 框架内置的全部界面文字；新增控件文字时在此登记。
constexpr std::array kBuiltin = {
    BuiltinText{"imfw.menu.file", "文件", "File"},
    BuiltinText{"imfw.menu.exit", "退出", "Exit"},
    BuiltinText{"imfw.menu.view", "视图", "View"},
    BuiltinText{"imfw.menu.theme", "主题", "Theme"},
    BuiltinText{"imfw.menu.theme_dark", "深色", "Dark"},
    BuiltinText{"imfw.menu.theme_light", "浅色", "Light"},
    BuiltinText{"imfw.menu.language", "语言 / Language", "Language / 语言"},
    BuiltinText{"imfw.menu.reset_layout", "重置布局", "Reset Layout"},
    BuiltinText{"imfw.workspace", "主工作区", "Workspace"},
    BuiltinText{"imfw.page.none", "未注册任何页面", "No pages registered"},
    BuiltinText{"imfw.page.leave_title", "切页确认", "Leave Page"},
    BuiltinText{"imfw.page.leave_default", "当前页面存在未保存状态，确定离开吗？",
                "This page has unsaved changes. Leave anyway?"},
    BuiltinText{"imfw.page.discard", "放弃修改并离开", "Discard and Leave"},
    BuiltinText{"imfw.page.stay", "留在当前页", "Stay"},
    BuiltinText{"imfw.confirm.title", "确认操作", "Confirm"},
    BuiltinText{"imfw.confirm.default", "确定执行该危险操作吗？", "Run this destructive action?"},
    BuiltinText{"imfw.ok", "确认", "OK"},
    BuiltinText{"imfw.cancel", "取消", "Cancel"},
    BuiltinText{"imfw.image.none", "无图像", "No image"},
    BuiltinText{"imfw.log", "日志", "Log"},
    BuiltinText{"imfw.log.search", "搜索关键字...", "Search..."},
    BuiltinText{"imfw.log.autoscroll", "自动滚动", "Auto scroll"},
    BuiltinText{"imfw.log.clear", "清空日志", "Clear"},
    BuiltinText{"imfw.log.time", "时间", "Time"},
    BuiltinText{"imfw.log.level", "等级", "Level"},
    BuiltinText{"imfw.log.message", "消息", "Message"},
    BuiltinText{"imfw.log.empty", "暂无日志", "No log entries"},
    BuiltinText{"imfw.log.no_match", "无匹配结果", "No matches"},
    BuiltinText{"imfw.search", "搜索...", "Search..."},
};

std::string Unescape(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 1 < value.size() && value[i + 1] == 'n') {
            out.push_back('\n');
            ++i;
        } else {
            out.push_back(value[i]);
        }
    }
    return out;
}

} // namespace

Localization::Localization() {
    Language_& zh  = languages_["zh-CN"];
    Language_& en  = languages_["en-US"];
    zh.displayName = "简体中文";
    en.displayName = "English";
    for (const BuiltinText& text : kBuiltin) {
        zh.strings.emplace(text.key, text.zh);
        en.strings.emplace(text.key, text.en);
    }
}

void Localization::AddLanguage(std::string_view code, std::string_view displayName,
                               const StringTable& strings) {
    Language_& language = languages_[std::string(code)];
    if (!displayName.empty()) {
        language.displayName = displayName;
    }
    for (const auto& [key, value] : strings) {
        language.strings.insert_or_assign(key, value);
    }
    ++revision_;
}

bool Localization::LoadLanguageFile(std::string_view code, std::string_view displayName,
                                    const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    StringTable strings;
    std::string line;
    bool        first = true;
    while (std::getline(file, line)) {
        std::string_view view(line);
        if (first && view.starts_with("\xEF\xBB\xBF")) {
            view.remove_prefix(3);
        }
        first = false;
        if (view.ends_with('\r')) {
            view.remove_suffix(1);
        }
        const std::size_t eq = view.find('=');
        if (view.starts_with('#') || eq == std::string_view::npos || eq == 0) {
            continue;
        }
        strings.insert_or_assign(std::string(view.substr(0, eq)), Unescape(view.substr(eq + 1)));
    }
    AddLanguage(code, displayName, strings);
    return true;
}

bool Localization::SetLanguage(std::string_view code) {
    if (languages_.find(code) == languages_.end()) {
        return false;
    }
    if (current_ != code) {
        current_ = code;
        ++revision_;
    }
    return true;
}

const std::string& Localization::Language() const noexcept {
    return current_;
}

std::vector<LanguageInfo> Localization::Languages() const {
    std::vector<LanguageInfo> result;
    result.reserve(languages_.size());
    for (const auto& [code, language] : languages_) {
        result.push_back({code, language.displayName});
    }
    return result;
}

std::uint64_t Localization::Revision() const noexcept {
    return revision_;
}

const char* Localization::Tr(const char* key) const noexcept {
    if (key == nullptr) {
        return "";
    }
    const std::string_view wanted(key);
    for (const std::string_view code : {std::string_view(current_), kFallbackLanguage}) {
        if (const auto language = languages_.find(code); language != languages_.end()) {
            const StringTable& strings = language->second.strings;
            if (const auto it = strings.find(wanted); it != strings.end()) {
                return it->second.c_str();
            }
        }
    }
    return key;
}

Localization& ActiveLocalization() {
    static Localization instance;
    return instance;
}

const char* Tr(const char* key) noexcept {
    return ActiveLocalization().Tr(key);
}

} // namespace imfw
