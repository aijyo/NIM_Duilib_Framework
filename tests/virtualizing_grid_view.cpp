#include "ui_components/virtualizing_grid_view/virtualizing_grid_view.h"
#include <cstdio>
#include <cstdlib>
#include <map>

namespace {
void Check(bool ok, const char* message)
{
    if (!ok) {
        std::fprintf(stderr, "VirtualizingGridView: %s\n", message);
        std::exit(1);
    }
}

class CardsWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimVirtualizingGridViewTest"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="460,280" shadowattached="false"><VBox>
            <Label name="title" text="other control" height="25"/>
            <VirtualizingGridView name="grid" itemcount="3" itemwidth="100" itemheight="48"
                                  gap="6" padding="4,4,4,4" selectioncolor="#14725e"/>
            </VBox></Window>)";
    }
};

void CheckTemplateReload(CardsWindow* window, ui::VirtualizingGridView* grid)
{
    const auto original = ui::GlobalManager::GetResourcePath();
    WCHAR temp[MAX_PATH], file[MAX_PATH];
    Check(::GetTempPathW(MAX_PATH, temp) && ::GetTempFileNameW(temp, L"dui", 0, file), "reserve test theme");
    const std::wstring theme = std::wstring(file) + L"_cards", folder = theme + L"\\controls";
    Check(::CreateDirectoryW(theme.c_str(), nullptr) && ::CreateDirectoryW(folder.c_str(), nullptr), "create card theme");
    const auto globals = theme + L"\\global.xml", cardFile = folder + L"\\course_card.xml";
    Check(::CopyFileW((original + L"global.xml").c_str(), globals.c_str(), TRUE), "copy palette to second theme");
    FILE* out = nullptr;
    Check(_wfopen_s(&out, cardFile.c_str(), L"wb") == 0, "create replacement template");
    std::fputs(R"(<Window><VBox><Label name="title"/><Label name="new_part"/></VBox></Window>)", out);
    Check(std::fclose(out) == 0, "write replacement template");

    const auto hwnd = window->GetHWND();
    ::ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    ::UpdateWindow(hwnd);
    int oldCards = 0, newCards = 0;
    grid->SetItems(300, [&](ui::Box* card, int) {
        if (card->FindSubControl(L"duration")) ++oldCards;
        if (card->FindSubControl(L"new_part")) ++newCards;
    });
    grid->SelectItem(178);
    const auto scroll = grid->GetScrollPos().cy;
    auto outside = window->FindControl(L"title");
    Check(oldCards && !newCards && scroll > 0, "scroll the open grid using the original template");
    ui::GlobalManager::ReloadSkin(theme);
    ::UpdateWindow(hwnd);
    Check(newCards == grid->GetRealizedCount() && newCards > 0 && grid->GetItemCount() == 300 &&
          grid->GetSelectedIndex() == 178 && grid->GetScrollPos().cy == scroll &&
          window->FindControl(L"title") == outside, "replace open cards without losing selection, scroll or host names");
    grid->SetItems(0, {});
    ui::GlobalManager::ReloadSkin(original);
    ::DeleteFileW(cardFile.c_str());
    ::DeleteFileW(globals.c_str());
    ::RemoveDirectoryW(folder.c_str());
    ::RemoveDirectoryW(theme.c_str());
    ::DeleteFileW(file);
}
}

void RunVirtualizingGridViewTests()
{
    auto window = new CardsWindow;
    HWND hwnd = window->Create(nullptr, L"", WS_POPUP, 0, false);
    Check(hwnd != nullptr, "create test window");
    auto grid = dynamic_cast<ui::VirtualizingGridView*>(window->FindControl(L"grid"));
    auto outside = window->FindControl(L"title");
    Check(grid && outside && grid->GetItemCount() == 3, "build grid and XML item count");
    window->AddClass(L"card_title_test", L"height=\"37\"");
    grid->SetAttribute(L"itemtemplate", LR"(<Window><VBox><Label class="card_title_test" name="title"/></VBox></Window>)");
    grid->SetPos(ui::UiRect(0, 30, 460, 250));
    int styledCards = 0, titleHeight = 37;
    ui::DpiManager::GetInstance()->ScaleInt(titleHeight);
    grid->SetItems(3, [&](ui::Box* card, int) {
        auto* title = card->FindSubControl(L"title");
        Check(title && title->GetFixedHeight() == titleHeight,
              "detached cards resolve the hosting window's local class");
        ++styledCards;
    });
    Check(styledCards == 3 && window->FindControl(L"title") == outside,
          "resolving card styles preserves the window name index");
    grid->SetItems(0, {});
    window->SetWindowResourcePath(L"controls");
    grid->SetAttribute(L"itemtemplate", L"course_card.xml");

    auto px = [](int size) { return ui::DpiManager::GetInstance()->ScaleInt(size); };
    const ui::UiRect wide(0, px(30), px(460), px(250));
    window->GetRoot()->SetPos(ui::UiRect(0, 0, px(460), px(280)));
    grid->SetPos(wide);
    std::map<ui::Box*, int> bound;
    std::map<int, ui::Box*> first_page;
    int binds = 0;
    grid->SetItems(100000, [&](ui::Box* card, int index) {
        auto label = dynamic_cast<ui::Label*>(card->FindSubControl(L"title"));
        Check(label && card->FindSubControl(L"duration"), "load window-relative card template");
        label->SetText(std::to_wstring(index));
        bound[card] = index;
        if (index < 24) first_page[index] = card;
        ++binds;
    });
    const int columns = grid->GetColumnCount(), realized = grid->GetRealizedCount();
    Check(columns == 4 && realized > columns && realized < 30 && binds == realized,
          "create a viewport-sized pool on first layout");
    Check(window->FindControl(L"title") == outside, "same-named template labels scoped to each card");
    int transitions = 0;
    grid->AttachSelect([&](ui::EventArgs*) { ++transitions; return true; });

    grid->SetScrollPosY(px(54));
    Check(binds - realized == columns && static_cast<int>(bound.size()) == realized,
          "one-row scroll only rebinds cells entering view");
    auto point = first_page[columns]->GetPosWithScrollOffset();
    LPARAM xy = MAKELPARAM(point.left + px(6), point.top + px(6));
    window->SendMessage(WM_MOUSEMOVE, 0, xy);
    window->SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, xy);
    window->SendMessage(WM_LBUTTONUP, 0, xy);
    Check(grid->GetSelectedIndex() == columns && window->GetFocus() == grid, "click visible scrolled card");
    window->SendMessage(WM_KEYDOWN, VK_DOWN);
    Check(grid->GetSelectedIndex() == 2 * columns, "navigate one visual row");
    window->SendMessage(WM_KEYDOWN, VK_END);
    Check(grid->GetSelectedIndex() == 99999 && transitions == 3 && grid->GetScrollPos().cy > px(100000),
          "jump to last model item and notify selection");
    Check(static_cast<int>(bound.size()) == realized && grid->GetRealizedCount() == realized,
          "end jump reuses original controls");
    bool foundLast = false;
    for (const auto& item : bound) {
        if (item.second == 99999) {
            foundLast = true;
            auto rect = item.first->GetPosWithScrollOffset();
            Check(rect.top >= wide.top && rect.bottom <= wide.bottom, "ensure last item visible");
        }
    }
    Check(foundLast, "last card bound");
    grid->SetPos(ui::UiRect(0, px(30), px(238), px(250)));
    Check(grid->GetColumnCount() == 2 && grid->GetRealizedCount() < realized,
          "reflow columns and shrink pool on resize");
    const int before = binds;
    grid->Refresh();
    Check(binds - before == grid->GetRealizedCount(), "refresh visible bindings only");
    grid->SetItemCount(2);
    Check(grid->GetRealizedCount() == 2 && grid->GetSelectedIndex() == -1 && transitions == 4 &&
          grid->GetScrollRange().cy == 0, "shrink dataset resets selection and obsolete scroll range");
    grid->SetItemCount(0);
    Check(grid->GetRealizedCount() == 0 && !grid->SelectItem(0) && !grid->EnsureVisible(-1),
          "handle empty dataset and invalid requests");
    Check(window->FindControl(L"title") == outside, "template destruction preserves external lookup");
    CheckTemplateReload(window, grid);
    ::DestroyWindow(hwnd);
    std::puts("PASS: XML virtual cards, scoped templates, viewport recycling, resize and mouse/keyboard selection");
}
