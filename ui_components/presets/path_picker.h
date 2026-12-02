#pragma once
#include "duilib/UIlib.h"

namespace ui {

class PathPicker : public HBox {
public:
    PathPicker();
    const std::wstring& GetPath() const { return path_; }
    void SetPath(const std::wstring& path, bool notify = true);
    RichEdit* GetEditor() const { return editor_; }
    void AttachPathChange(const EventCallback& callback) { OnEvent[kEventValueChange] += callback; }
    // True when the owner dialog accepts a selection, including the existing path.
    bool Browse();
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;

private:
    void Paint(IRenderContext* render, const UiRect& rect) override;
    void PaintBorder(IRenderContext* render) override;
    class BrowseButton;
    enum class Mode { Open, Save, Folder };
    Mode mode_ = Mode::Open;
    RichEdit* editor_;
    BrowseButton* button_;
    std::wstring path_, filter_, title_, extension_, focus_border_;
    bool writing_ = false;
};

} // namespace ui
