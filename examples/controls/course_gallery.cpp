#include "stdafx.h"
#include "course_gallery.h"
#include "studio_controls.h"

#include <set>

namespace {

constexpr int kCourseCount = 5000;
struct Topic {
    const wchar_t* title;
    const wchar_t* subject;
    unsigned icon;
};
const Topic kTopics[] = {
    {L"色彩与对比", L"视觉设计", 0xe790}, {L"键盘交互", L"交互设计", 0xe765},
    {L"网格与排版", L"视觉设计", 0xe80a}, {L"字体与阅读", L"视觉设计", 0xe8d2},
    {L"声音剪辑", L"媒体制作", 0xe8d6}, {L"镜头语言", L"媒体制作", 0xe714},
    {L"信息架构", L"交互设计", 0xe8b7}, {L"数据可视化", L"数据分析", 0xe9f9}
};

const Topic& GetTopic(int index) { return kTopics[index % _countof(kTopics)]; }

std::wstring CourseTitle(int index)
{
    wchar_t number[8];
    swprintf_s(number, L"%04d", index + 1);
    return std::wstring(GetTopic(index).title) + L" · " + number;
}

bool Matches(int index, const std::wstring& query)
{
    return query.empty() || CourseTitle(index).find(query) != std::wstring::npos ||
           std::wstring(GetTopic(index).subject).find(query) != std::wstring::npos;
}

class CourseGallery : public ui::WindowImplBase {
public:
    std::wstring GetSkinFolder() override { return L"controls"; }
    std::wstring GetSkinFile() override { return L"course_gallery.xml"; }
    std::wstring GetWindowClassName() const override { return L"ControlsCourseGallery"; }

    void InitWindow() override
    {
        grid_ = static_cast<ui::VirtualizingGridView*>(FindControl(L"cards"));
        search_ = static_cast<ui::AutoSuggestBox*>(FindControl(L"search"));
        auto* picker = static_cast<ui::TimePicker*>(FindControl(L"reminder"));
        auto* favorite = static_cast<ui::Button*>(FindControl(L"favorite"));
        search_->SetQueryCallback([this](ui::AutoSuggestBox::RequestId id, const std::wstring& query) {
            std::vector<ui::AutoSuggestBox::Item> suggestions;
            for (int i = 0; i < kCourseCount && suggestions.size() < 6; ++i) {
                if (Matches(i, query)) suggestions.push_back({std::to_wstring(i), CourseTitle(i)});
            }
            search_->SetSuggestions(id, suggestions);
        });
        search_->SetSubmitCallback([this](const std::wstring& text, const std::wstring& key) {
            if (key.empty()) Filter(text);
            else {
                const int index = _wtoi(key.c_str());
                Filter(L"");
                grid_->SelectItem(index);
            }
        });
        search_->AttachQueryChange([this](ui::EventArgs*) {
            if (search_->GetText().empty() && !filter_.empty()) Filter(L"");
            return true;
        });
        grid_->AttachSelect([this](ui::EventArgs*) { UpdateSelection(); return true; });
        favorite->AttachClick([this](ui::EventArgs*) {
            int course = SelectedCourse();
            if (course >= 0) {
                if (favorites_.count(course)) favorites_.erase(course);
                else favorites_.insert(course);
                static_cast<ui::Badge*>(FindControl(L"favorite_count"))->SetValue(static_cast<int>(favorites_.size()));
                UpdateSelection();
            }
            return true;
        });
        picker->AttachValueChange([this, picker](ui::EventArgs*) {
            SetLabel(L"reminder_summary", L"提醒 " + picker->GetValue());
            return true;
        });
        SetLabel(L"reminder_summary", L"提醒 " + picker->GetValue());
        auto* reload = static_cast<ui::Button*>(FindControl(L"reload_courses"));
        auto* skeleton = static_cast<gallery::CourseSkeleton*>(FindControl(L"skeleton"));
        reload->AttachClick([this, reload, skeleton](ui::EventArgs*) {
            reload->SetEnabled(false);
            skeleton->Load([this, reload]() { Filter(filter_); reload->SetEnabled(true); });
            return true;
        });
        Filter(L"");
    }

private:
    void SetLabel(const wchar_t* name, const std::wstring& text)
    {
        static_cast<ui::Label*>(FindControl(name))->SetText(text);
    }

    void Filter(const std::wstring& query)
    {
        filter_ = query;
        courses_.clear();
        for (int i = 0; i < kCourseCount; ++i) if (Matches(i, query)) courses_.push_back(i);
        grid_->SetItems(static_cast<int>(courses_.size()), [this](ui::Box* card, int offset) {
            const int index = courses_[offset];
            const auto& topic = GetTopic(index);
            if (auto* icon = dynamic_cast<ui::FontIcon*>(card->FindSubControl(L"course_icon"))) icon->SetCodePoint(topic.icon);
            if (auto* subject = dynamic_cast<ui::Label*>(card->FindSubControl(L"subject"))) subject->SetText(topic.subject);
            if (auto* title = dynamic_cast<ui::Label*>(card->FindSubControl(L"title"))) title->SetText(CourseTitle(index));
            if (auto* duration = dynamic_cast<ui::Label*>(card->FindSubControl(L"duration")))
                duration->SetText(std::to_wstring(10 + index % 36) + L" 分钟");
        });
        if (!courses_.empty()) grid_->SelectItem(0);
        FindControl(L"empty")->SetVisible(courses_.empty());
        SetLabel(L"results", std::to_wstring(courses_.size()) + L" 门课程");
        UpdateSelection();
    }

    int SelectedCourse() const
    {
        int offset = grid_->GetSelectedIndex();
        return offset >= 0 && offset < static_cast<int>(courses_.size()) ? courses_[offset] : -1;
    }

    void UpdateSelection()
    {
        const int index = SelectedCourse();
        auto* favorite = static_cast<ui::Button*>(FindControl(L"favorite"));
        favorite->SetEnabled(index >= 0);
        favorite->SetText(favorites_.count(index) ? L"取消收藏" : L"收藏课程");
        SetLabel(L"selected_course", index >= 0 ? CourseTitle(index) : L"未选择课程");
    }

    ui::VirtualizingGridView* grid_ = nullptr;
    ui::AutoSuggestBox* search_ = nullptr;
    std::vector<int> courses_;
    std::set<int> favorites_;
    std::wstring filter_;
};

} // namespace

ui::WindowImplBase* CreateCourseGallery()
{
    return new CourseGallery;
}
