#include "base/base.h"
#include "duilib/UIlib.h"
#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "Line %d: %s\n", __LINE__, #condition); return 1; } } while (false)

class TestWindow : public ui::Window {
public:
    std::wstring GetWindowClassName() const override { return L"NimDuilibCoreRegressionWindow"; }
};

int RunCoreChecks(int argc, wchar_t** argv) {
    ui::CMarkup markup;
    CHECK(markup.Load(L"<Window><Box/><VBox /></Window>"));
    ui::CMarkupNode child = markup.GetRoot().GetChild();
    CHECK(std::wstring(child.GetName()) == L"Box");
    CHECK(!child.HasChildren());
    CHECK(child.GetSibling().IsValid());
    CHECK(std::wstring(child.GetSibling().GetName()) == L"VBox");
    markup.Release();
    CHECK(!markup.GetRoot().IsValid() && !markup.IsValid());
    CHECK(markup.Load(L"<First />"));
    CHECK(markup.Load(L"<Second />"));
    CHECK(std::wstring(markup.GetRoot().GetName()) == L"Second");
    BYTE bytes[] = "<Memory><Control/></Memory>";
    CHECK(markup.LoadFromMem(bytes, sizeof(bytes) - 1));
    CHECK(std::wstring(markup.GetRoot().GetChild().GetName()) == L"Control");
    CHECK(!markup.Load(L"  <!--no elements-->"));
    CHECK(!markup.GetRoot().IsValid());
    CHECK(!markup.LoadFromMem(bytes, sizeof(bytes) - 1, ui::XMLFILE_ENCODING_UNICODE));
    for (bool bigEndian : {false, true}) {
        const std::wstring text = L"<Doc value=\"\u4e2d\"/>";
        const BYTE hi = bigEndian ? 0xfe : 0xff;
        const BYTE lo = bigEndian ? 0xff : 0xfe;
        std::vector<BYTE> encoded{hi, lo};
        for (WCHAR ch : text) {
            encoded.push_back(static_cast<BYTE>(bigEndian ? ch >> 8 : ch));
            encoded.push_back(static_cast<BYTE>(bigEndian ? ch : ch >> 8));
        }
        const auto original = encoded;
        for (int n = 0; n < 2; ++n) {
            CHECK(markup.LoadFromMem(encoded.data(), static_cast<DWORD>(encoded.size()), ui::XMLFILE_ENCODING_UNICODE));
            CHECK(std::wstring(markup.GetRoot().GetAttributeValue(L"value")) == L"\u4e2d");
            CHECK(encoded == original);
        }
        encoded.push_back(0);
        CHECK(!markup.LoadFromMem(encoded.data(), static_cast<DWORD>(encoded.size()), ui::XMLFILE_ENCODING_UNICODE));
        CHECK(!markup.GetRoot().IsValid());
    }
    CHECK(markup.Load(L"<Recovered/>"));
    CHECK(std::wstring(markup.GetRoot().GetName()) == L"Recovered");

    WCHAR dir[MAX_PATH], file[MAX_PATH];
    CHECK(::GetTempPathW(MAX_PATH, dir));
    CHECK(::GetTempFileNameW(dir, L"dui", 0, file));
    CHECK(!markup.LoadFromFile(file));
    CHECK(!markup.GetRoot().IsValid());
    HANDLE writer = ::CreateFileW(file, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(writer != INVALID_HANDLE_VALUE);
    DWORD written;
    CHECK(::WriteFile(writer, bytes, sizeof(bytes) - 1, &written, nullptr) && written == sizeof(bytes) - 1);
    ::CloseHandle(writer);
    CHECK(markup.LoadFromFile(file));
    CHECK(::DeleteFileW(file));

    ui::WindowBuilder builder;
    std::unique_ptr<ui::Box> first(builder.Create(L"<Window><Box><Label/><Button/></Box></Window>"));
    CHECK(first && first->GetCount() == 2);
    std::unique_ptr<ui::Box> next(builder.Create(L"<Window><VBox><Control/></VBox></Window>"));
    CHECK(next && next->GetCount() == 1 && dynamic_cast<ui::VBox*>(next.get()));

    TestWindow window;
    HWND hwnd = window.Create(nullptr, L"", WS_POPUP, 0, false);
    CHECK(hwnd);
    ui::Box* root = new ui::Box();
    CHECK(window.AttachDialog(root));
    // A builder can set the window for attribute resolution before tree registration.
    ui::Control* pending = new ui::Control();
    pending->SetWindow(&window);
    pending->SetName(L"Pending");
    CHECK(!window.FindControl(L"Pending"));
    CHECK(root->Add(pending));
    CHECK(window.FindControl(L"Pending") == pending);
    pending->SetName(L"pending");
    CHECK(!window.FindControl(L"Pending"));
    CHECK(window.FindControl(L"pending") == pending);
    pending->SetUTF8Name("\xe4\xb8\xad");
    CHECK(window.FindControl(L"\u4e2d") == pending && !window.FindControl(L"pending"));
    pending->SetName(L"");
    CHECK(!window.FindControl(L"\u4e2d") && !window.FindControl(L""));
    auto* unnamed = new ui::Control;
    CHECK(root->Add(unnamed));
    unnamed->SetName(L"Shared");
    pending->SetName(L"Shared");
    CHECK(window.FindControl(L"Shared") == pending);
    unnamed->SetName(L"Former");
    CHECK(window.FindControl(L"Former") == unnamed);
    CHECK(window.FindControl(L"Shared") == pending);
    CHECK(root->Remove(unnamed));
    ::SendMessage(hwnd, WM_APP + 1, 0, 0);
    CHECK(!window.FindControl(L"Former"));

    TestWindow secondWindow;
    HWND secondHandle = secondWindow.Create(nullptr, L"", WS_POPUP, 0, false);
    CHECK(secondHandle);
    ui::Box* secondRoot = new ui::Box();
    CHECK(secondWindow.AttachDialog(secondRoot));
    root->SetAutoDestroy(false);
    CHECK(root->Remove(pending));
    root->SetAutoDestroy(true);
    CHECK(secondRoot->Add(pending));
    CHECK(!window.FindControl(L"Shared"));
    CHECK(secondWindow.FindControl(L"Shared") == pending);
    pending->SetName(L"Moved");
    CHECK(secondWindow.FindControl(L"Moved") == pending && !secondWindow.FindControl(L"Shared"));
    CHECK(secondRoot->Remove(pending));
    ::SendMessage(secondHandle, WM_APP + 1, 0, 0);
    CHECK(!secondWindow.FindControl(L"Moved"));
    ::DestroyWindow(secondHandle);
    auto* oldControl = new ui::Control();
    oldControl->SetName(L"status");
    CHECK(root->Add(oldControl) && root->Remove(oldControl));
    auto* replacement = new ui::Control();
    replacement->SetName(L"status");
    CHECK(root->Add(replacement));
    CHECK(window.FindControl(L"status") == replacement);
    ::SendMessage(hwnd, WM_APP + 1, 0, 0);
    CHECK(window.FindControl(L"status") == replacement);
    CHECK(root->Remove(replacement));
    ::SendMessage(hwnd, WM_APP + 1, 0, 0);
    CHECK(!window.FindControl(L"status"));
    ::DestroyWindow(hwnd);
    for (int i = 1; i < argc; ++i) {
        CHECK(markup.LoadFromFile(argv[i]));
        CHECK(markup.GetRoot().IsValid());
    }
    std::printf("Parsed %d repository skins. Core regression checks passed.\n", argc - 1);
    return 0;
}
