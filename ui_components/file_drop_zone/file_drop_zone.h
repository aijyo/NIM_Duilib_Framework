#pragma once
#include "duilib/UIlib.h"
#include <oleidl.h>
#include <functional>

namespace ui {
class FileDropRouter;

class FileDropZone : public VBox {
public:
    using Paths = std::vector<std::wstring>;
    using Changed = std::function<void(const Paths&)>;
    FileDropZone();
    ~FileDropZone() override;
    void SetWindow(Window* window, Box* parent, bool init = true) override;
    void SetWindow(Window* window) override;
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    bool Browse();
    bool SubmitPaths(const Paths& paths);
    const Paths& GetPaths() const { return paths_; }
    std::wstring GetFeedback() const;
    void AttachFiles(Changed callback) { changed_ = std::move(callback); }
    // Returns an AddRef'd target. Hosts with their own OLE target can forward calls to it.
    IDropTarget* AcquireWindowDropTarget() const;
    bool IsDropRegistered() const;
private:
    friend class FileDropRouter;
    void AttachRouter(Window* window);
    std::wstring Validate(const Paths& paths) const;
    bool Preview(const Paths& paths);
    void RestoreFeedback();
    Button* browse_;
    Label* status_;
    Paths paths_, extensions_;
    size_t maxFiles_ = 0;
    std::wstring feedback_;
    Changed changed_;
    FileDropRouter* router_ = nullptr;
};
} // namespace ui
