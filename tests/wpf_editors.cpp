#include "duilib/UIlib.h"
#include "ui_components/file_drop_zone/file_drop_zone.h"
#include "ui_components/schema_form/schema_form.h"
#include "ui_components/collection_editor/collection_editor.h"
#include "ui_components/property_grid/property_grid.h"
#include "ui_components/search_combo/search_combo.h"
#include "ui_components/spin_box/spin_box.h"
#include <shellapi.h>
#include <shlobj.h>
#include <dlgs.h>
#include <commdlg.h>
#include <cstdio>
#include <cstdlib>

namespace {
void Require(bool condition, const char* message) {
    if (!condition) { std::fprintf(stderr, "WPF editors: %s\n", message); std::exit(1); }
}

class EditorWindow : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimWpfEditorsTest"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override {
        return LR"(<Window size="680,700" shadowattached="false"><VBox>
          <SchemaForm name="record">
            <SchemaField key="mode" label="Mode" type="enum" options="a=Alpha|b=Beta"/>
            <SchemaField key="name" label="Name" required="true" visiblewhen="mode=b"/>
            <SchemaField key="count" type="number" min="0" max="10" defaultvalue="2" readonlywhen="mode=a"/>
          </SchemaForm>
          <CollectionEditor name="entries" displayfield="name">
            <SchemaField key="name" label="Name" required="true"/>
            <SchemaField key="enabled" type="bool" defaultvalue="true"/>
          </CollectionEditor>
          <FileDropZone name="zone1" extensions="*.XML" maxfiles="2"/>
          <FileDropZone name="zone2" extensions=".txt" maxfiles="1"/>
        </VBox></Window>)";
    }
};

void CheckForm(EditorWindow& window) {
    auto form = dynamic_cast<ui::SchemaForm*>(window.FindControl(L"record"));
    Require(form && form->GetFields().size() == 3, "XML schema field declarations");
    Require(form->Load({{L"mode",L"a"},{L"unknown",L"keep"}}), "load partial record");
    Require(!form->GetField(L"name")->IsVisible() && form->GetField(L"count")->IsReadOnly() &&
            !form->SetDraftValue(L"count",L"3") && form->Save(), "skip hidden required field, lock dependent number");
    auto mode = dynamic_cast<ui::SearchComboBox*>(form->GetField(L"mode")->GetEditor());
    Require(mode && mode->GetItems().at(1) == L"Beta" && mode->SelectItem(1) &&
            form->GetDraft().at(L"mode") == L"b" && form->GetField(L"name")->IsVisible(), "display text maps to stable key");
    Require(!form->Save() && window.GetFocus() == form->GetField(L"name")->GetEditor(), "required error focuses real input");
    auto edit = static_cast<ui::RichEdit*>(form->GetField(L"name")->GetEditor());
    edit->SetText(L"draft");
    Require(!form->SetDraftValue(L"count",L"20") && form->GetSaved().at(L"mode") == L"a", "range and transaction isolation");
    auto number = static_cast<ui::SpinBox*>(form->GetField(L"count")->GetEditor());
    number->GetEditor()->SetText(L"7");
    int saves = 0;
    form->AttachSaved([&](const ui::FormRecord& record) {
        Require(record.at(L"count") == L"7" && record.at(L"unknown") == L"keep", "uncommitted numeric text and opaque keys retained");
        ++saves;
    });
    Require(form->Save() && form->GetSaved().at(L"name") == L"draft" && saves == 1, "save current focused edits");
    auto saved = form->GetSaved();
    Require(!form->Load({{L"mode",L"Beta"}}) && form->GetSaved() == saved, "invalid external record loads atomically");
    form->SetDraftValue(L"name",L"bad");
    form->SetValidator([](const ui::FieldDescriptor& field, const ui::FormRecord& row) {
        return field.key == L"name" && row.at(L"name") == L"bad" ? std::wstring(L"rejected") : std::wstring();
    });
    Require(!form->Save() && form->GetError().find(L"rejected") != std::wstring::npos, "custom field error");
    form->Cancel();
    Require(form->GetDraft() == saved && form->GetError().empty(), "restore committed record");
}

void CheckCollection(EditorWindow& window) {
    auto collection = dynamic_cast<ui::CollectionEditor*>(window.FindControl(L"entries"));
    Require(collection && collection->GetForm()->GetFields().size() == 2, "collection schema from XML");
    ui::CollectionEditor::Records original = {{{L"name",L"one"},{L"enabled",L"true"},{L"opaque",L"1"}}};
    Require(collection->Load(original) && collection->DuplicateRecord(), "clone record");
    Require(collection->GetForm()->SetDraftValue(L"name",L"two") && collection->MoveRecord(-1), "edit duplicate and move");
    Require(collection->AddRecord() && collection->SelectRecord(0), "retain incomplete draft across selections");
    int saves = 0;
    collection->AttachSaved([&](const ui::CollectionEditor::Records&) { ++saves; });
    Require(!collection->Save() && collection->GetSelectedIndex() == 2 && !collection->GetForm()->GetError().empty() &&
            collection->GetSaved() == original && !saves, "all rows validated before publishing");
    Require(collection->RemoveRecord() && collection->Save() && saves == 1, "remove invalid row and save");
    const auto saved = collection->GetSaved();
    Require(saved.size() == 2 && saved[0].at(L"name") == L"two" && saved[1].at(L"name") == L"one" &&
            saved[0].at(L"opaque") == L"1", "stable ordering and unknown attributes");
    collection->RemoveRecord();
    collection->RemoveRecord();
    Require(collection->GetSelectedIndex() == -1 && !collection->MoveRecord(1), "empty collection");
    collection->Cancel();
    Require(collection->GetDraft() == saved && collection->GetSelectedIndex() == 0, "cancel collection operations");
    Require(!collection->Load({{{L"enabled",L"invalid"}}}) && collection->GetSaved() == saved, "malformed collection leaves saved state intact");
}

// A standard clipboard data object for CF_HDROP with Unicode names. GetData transfers an independent HGLOBAL.
class FileData : public IDataObject {
public:
    explicit FileData(const ui::FileDropZone::Paths& paths) {
        for (const auto& path : paths) { names_.append(path); names_.push_back(0); }
        names_.push_back(0);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** pp) override {
        if (!pp) return E_POINTER;
        if (id == IID_IUnknown || id == IID_IDataObject) { *pp = this; AddRef(); return S_OK; }
        *pp = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs_; }
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* fmt) override {
        return fmt && fmt->cfFormat == CF_HDROP && (fmt->tymed & TYMED_HGLOBAL) ? S_OK : DV_E_FORMATETC;
    }
    HRESULT STDMETHODCALLTYPE GetData(FORMATETC* fmt, STGMEDIUM* medium) override {
        if (!medium) return E_POINTER;
        if (FAILED(QueryGetData(fmt))) return DV_E_FORMATETC;
        const size_t bytes = names_.size() * sizeof(wchar_t);
        HGLOBAL block = ::GlobalAlloc(GHND,sizeof(DROPFILES) + bytes);
        if (!block) return E_OUTOFMEMORY;
        auto drop = static_cast<DROPFILES*>(::GlobalLock(block));
        if (!drop) { ::GlobalFree(block); return E_OUTOFMEMORY; }
        drop->pFiles = sizeof(DROPFILES);
        drop->fWide = TRUE;
        memcpy(drop + 1,names_.data(),bytes);
        ::GlobalUnlock(block);
        medium->tymed = TYMED_HGLOBAL; medium->hGlobal = block; medium->pUnkForRelease = nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*,STGMEDIUM*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*,FORMATETC*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC*,STGMEDIUM*,BOOL) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD,IEnumFORMATETC**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*,DWORD,IAdviseSink*,DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }
private:
    ULONG refs_ = 1;
    std::wstring names_;
};

POINTL PointIn(ui::Control* zone) {
    auto rect = zone->GetPosWithScrollOffset();
    POINT point = {rect.left + 10, rect.top + 10};
    ::ClientToScreen(zone->GetWindow()->GetHWND(), &point);
    return {point.x,point.y};
}

HWND browseOwner;
std::wstring browseSelection;
DWORD dialogStart;
bool sawDialog;
int dialogTicks;
BOOL CALLBACK FindFileNameEdit(HWND child, LPARAM result) {
    wchar_t type[32] = {};
    ::GetClassNameW(child,type,32);
    if (!wcscmp(type,L"Edit") && (::GetDlgCtrlID(child) == cmb13 || ::GetDlgCtrlID(child) == edt1)) {
        *reinterpret_cast<HWND*>(result) = child;
        return FALSE;
    }
    return TRUE;
}
void CALLBACK SelectFile(HWND,UINT,UINT_PTR,DWORD) {
    Require(::GetTickCount() - dialogStart < 15000, "native picker deadline");
    HWND dialog = ::GetLastActivePopup(browseOwner);
    wchar_t type[32] = {};
    if (!dialog || ::GetWindow(dialog,GW_OWNER) != browseOwner || !::IsWindowVisible(dialog) ||
        !::GetClassNameW(dialog,type,32) || wcscmp(type,L"#32770") != 0) return;
    sawDialog = true;
    if (++dialogTicks == 1 && !browseSelection.empty()) {
        HWND edit = nullptr;
        ::EnumChildWindows(dialog,FindFileNameEdit,reinterpret_cast<LPARAM>(&edit));
        if (edit) ::SetWindowTextW(edit,browseSelection.c_str());
        else ::SendMessageW(dialog,CDM_SETCONTROLTEXT,edt1,reinterpret_cast<LPARAM>(browseSelection.c_str()));
    }
    const auto action = browseSelection.empty() ? IDCANCEL : IDOK;
    if (dialogTicks >= 3 && ::IsWindowEnabled(::GetDlgItem(dialog,action)))
        ::PostMessageW(dialog,WM_COMMAND,action,0);
}
bool TryBrowse(ui::FileDropZone& zone, const std::wstring& chosen) {
    sawDialog = false; dialogTicks = 0; browseOwner = zone.GetWindow()->GetHWND(); browseSelection = chosen; dialogStart = ::GetTickCount();
    const auto timer = ::SetTimer(nullptr,0,150,SelectFile);
    Require(timer != 0, "native picker timer");
    const bool result = zone.Browse();
    ::KillTimer(nullptr,timer);
    Require(sawDialog,"native picker owner");
    return result;
}

class ExistingDropHost : public ui::WindowImplBase {
public:
    std::wstring GetWindowClassName() const override { return L"NimExternalDropHostTest"; }
    std::wstring GetSkinFolder() override { return L""; }
    std::wstring GetSkinFile() override { return LR"(<Window size="320,100" shadowattached="false"><VBox/></Window>)"; }
};

void CheckExternalHost(IDropTarget* external, FileData& data, const ui::FileDropZone::Paths& expected) {
    auto host = new ExistingDropHost;
    auto hwnd = host->Create(nullptr,L"Existing OLE host",WS_POPUP,WS_EX_TOOLWINDOW,false);
    Require(hwnd && SUCCEEDED(::RegisterDragDrop(hwnd,external)), "register existing host-owned target");
    auto root = static_cast<ui::Box*>(host->GetRoot());
    root->SetDelayedDestroy(false);
    auto zone = new ui::FileDropZone;
    Require(root->Add(zone) && !zone->IsDropRegistered(), "existing OLE registration respected");
    root->SetPos(ui::UiRect(0,0,320,100));
    auto forwarded = zone->AcquireWindowDropTarget();
    DWORD effect = DROPEFFECT_COPY;
    Require(forwarded && SUCCEEDED(forwarded->Drop(&data,0,PointIn(zone),&effect)) &&
            effect == DROPEFFECT_COPY && zone->GetPaths() == expected, "external owner can forward to zone");
    forwarded->Release();
    root->Remove(zone);
    Require(::RegisterDragDrop(hwnd,external) == DRAGDROP_E_ALREADYREGISTERED, "removing zone preserves external registration");
    ::RevokeDragDrop(hwnd);
    ::DestroyWindow(hwnd);
}

void CheckDrop(EditorWindow& window) {
    using Paths = ui::FileDropZone::Paths;
    auto first = dynamic_cast<ui::FileDropZone*>(window.FindControl(L"zone1"));
    auto second = dynamic_cast<ui::FileDropZone*>(window.FindControl(L"zone2"));
    Require(first && second && first->IsDropRegistered() && second->IsDropRegistered(), "OLE target registered for host");
    IDropTarget* target = first->AcquireWindowDropTarget();
    IDropTarget* same = second->AcquireWindowDropTarget();
    Require(target && same == target, "one OLE registration per HWND");
    same->Release();
    auto prefix = ui::GlobalManager::GetResourcePath() + L"controls\\";
    Paths inputs = {prefix + L"advanced.xml", prefix + L"controls.xml"};
    for (const auto& file : inputs)
        Require(::GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES, "locate drop fixtures under active theme");
    FileData data(inputs);
    DWORD effect = DROPEFFECT_COPY;
    target->DragEnter(&data,0,PointIn(first),&effect);
    Require(effect == DROPEFFECT_COPY && first->GetFeedback().find(L"2") != std::wstring::npos && first->GetPaths().empty(), "HDROP preview before commit");
    effect = DROPEFFECT_COPY;
    target->DragOver(0, PointIn(second), &effect);
    Require(effect == DROPEFFECT_NONE && second->GetFeedback().find(L"1") != std::wstring::npos, "route two zones with per-zone validation");
    effect = DROPEFFECT_COPY;
    target->DragOver(0,PointIn(first),&effect);
    int accepted = 0;
    first->AttachFiles([&](const Paths&) { ++accepted; });
    effect = DROPEFFECT_COPY | DROPEFFECT_MOVE;
    target->Drop(&data,0,PointIn(first),&effect);
    Require(effect == DROPEFFECT_COPY && first->GetPaths() == inputs && second->GetPaths().empty() && accepted == 1,"real multi-file drop commits matched zone once");
    FileData one({inputs.front()});
    effect = DROPEFFECT_COPY;
    target->DragEnter(&one,0,PointIn(second),&effect);
    Require(effect == DROPEFFECT_NONE && !second->GetFeedback().empty(), "reject file type");
    target->DragLeave();
    Require(!first->SubmitPaths({inputs.front(),inputs.back(),inputs.front()}) && first->GetPaths() == inputs && accepted == 1,"rejected selection keeps prior files");
    first->SetEnabled(false);
    effect = DROPEFFECT_COPY;
    target->DragEnter(&data,0,PointIn(first),&effect);
    Require(effect == DROPEFFECT_NONE, "inactive drop zone ignored");
    first->SetEnabled(true);
    target->DragLeave();
    CheckExternalHost(target,data,inputs);
    const auto nativeDialogs = ::_wgetenv(L"NIM_TEST_PICKER_DIALOGS");
    if (nativeDialogs && wcscmp(nativeDialogs,L"1") == 0) {
        Require(!TryBrowse(*first,L"") && first->GetPaths() == inputs && accepted == 1, "browse cancel keeps old selection");
        Require(TryBrowse(*first,inputs.back()) && first->GetPaths() == Paths{inputs.back()} && accepted == 2, "browse accepts via same file callback");
        const auto multi = L"\"" + inputs.front() + L"\" \"" + inputs.back() + L"\"";
        Require(TryBrowse(*first,multi) && first->GetPaths() == inputs && accepted == 3, "native multi-selection parses directory and file list");
    }
    ::DestroyWindow(window.GetHWND());
    effect = DROPEFFECT_COPY;
    target->DragEnter(&data,0,{0,0},&effect);
    Require(effect == DROPEFFECT_NONE, "retained COM target after owner dies");
    target->Release();
}
}

void RunWpfEditorTests() {
    auto window = new EditorWindow;
    Require(window->Create(nullptr,L"WPF editor controls",WS_POPUP,WS_EX_TOOLWINDOW,false) != nullptr, "create test window");
    window->GetRoot()->SetPos(ui::UiRect(0,0,680,700));
    CheckForm(*window);
    CheckCollection(*window);
    window->GetRoot()->SetPos(ui::UiRect(0,0,680,700));
    CheckDrop(*window);
    auto transient = std::unique_ptr<ui::CollectionEditor>(new ui::CollectionEditor);
    ui::FieldDescriptor transientField;
    transientField.key = L"name";
    Require(transient->AddField(transientField) && transient->AddRecord(), "create temporary page");
    transient->GetForm()->SetValidator([&](const ui::FieldDescriptor& field, const ui::FormRecord& record) {
        transient.reset();
        Require(field.key == L"name" && record.count(L"name") == 1, "validation inputs survive owner teardown");
        return std::wstring();
    });
    Require(!transient->Save() && !transient, "synchronous validation may close the page");
    std::puts("PASS: schema and collection editing, conditional validation, OLE multi-file drop routing");
}
