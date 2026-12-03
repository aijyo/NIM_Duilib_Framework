#include "stdafx.h"
#include "gallery_resources.h"

namespace gallery
{
namespace
{
bool english_ = false;
bool dark_ = false;
struct Message
{
    std::vector<std::wstring> parts;
    std::wstring format;
    size_t literalLength = 0;
};
std::vector<Message> messages;

std::vector<std::wstring> SplitSlots(const std::wstring &source)
{
    std::vector<std::wstring> parts;
    size_t start = 0, pos;
    while ((pos = source.find(L"{}", start)) != std::wstring::npos)
    {
        parts.push_back(source.substr(start, pos - start));
        start = pos + 2;
    }
    parts.push_back(source.substr(start));
    return parts;
}

std::wstring Literal(const std::wstring &source)
{
    std::wstring value;
    return ui::MutiLanSupport::GetInstance()->TryGetString(L"caption." + source, value) ? value : source;
}

bool FormatMessage(const Message &message, const std::wstring &source, std::wstring &result)
{
    const auto &parts = message.parts;
    if (source.compare(0, parts.front().size(), parts.front()) != 0)
        return false;
    size_t offset = parts.front().size();
    std::vector<std::wstring> slots;
    for (size_t i = 1; i < parts.size(); ++i)
    {
        const auto &separator = parts[i];
        const size_t pos = separator.empty() ? source.size() : source.find(separator, offset);
        if (pos == std::wstring::npos || pos == offset)
            return false;
        slots.push_back(Literal(source.substr(offset, pos - offset)));
        offset = pos + separator.size();
    }
    if (offset != source.size())
        return false;
    result = message.format;
    size_t begin = 0;
    for (const auto &slot : slots)
    {
        const size_t pos = result.find(L"{}", begin);
        if (pos == std::wstring::npos)
            return false;
        result.replace(pos, 2, slot);
        begin = pos + slot.size();
    }
    return true;
}
} // namespace

bool English()
{
    return english_;
}
bool Dark()
{
    return dark_;
}

std::wstring Caption(const std::wstring &source)
{
    if (!english_ ||
        std::none_of(source.begin(), source.end(), [](wchar_t c) { return c >= 0x3400 && c <= 0x9fff; }))
        return source;
    if (source.size() > 2048 || source.front() == L'<') return source;
    std::wstring result;
    if (ui::MutiLanSupport::GetInstance()->TryGetString(L"caption." + source, result))
        return result;
    for (const auto &message : messages)
        if (FormatMessage(message, source, result))
            return result;
    return source;
}

bool SetEnglish(bool english)
{
    const auto root = nbase::win32::GetCurrentModuleDirectory() + L"resources\\lang\\";
    const auto file = root + (english ? L"en_US" : L"zh_CN") + L"\\gdstrings.ini";
    auto *strings = ui::MutiLanSupport::GetInstance();
    if (!strings->LoadStringTable(file))
        return false;
    english_ = english;
    messages.clear();
    if (english)
    {
        for (size_t i = 0;; ++i)
        {
            const auto index = std::to_wstring(i);
            std::wstring source, format;
            if (!strings->TryGetString(L"pattern." + index, source) ||
                !strings->TryGetString(L"format." + index, format))
                break;
            auto parts = SplitSlots(source);
            const size_t literalLength = source.size() - 2 * (parts.size() - 1);
            messages.push_back({std::move(parts), format, literalLength});
        }
    }
    // Specific status messages take precedence over a generic label such as "{} · {}".
    std::stable_sort(messages.begin(), messages.end(), [](const Message& a,const Message& b) {
        return a.literalLength > b.literalLength;
    });
    strings->SetDisplayTranslator(english ? ui::MutiLanSupport::DisplayTranslator(Caption) : nullptr);
    return true;
}

void SetDark(bool dark)
{
    dark_ = dark;
    const auto resources = ui::GlobalManager::GetResourcePath();
    ui::GlobalManager::ReloadSkin(resources, dark ? L"controls/skins/graphite.xml" : L"controls/skins/blue.xml");
}
} // namespace gallery
