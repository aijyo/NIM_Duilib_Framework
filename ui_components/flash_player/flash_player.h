#pragma once
#include "base/base.h"
#include "duilib/UIlib.h"

namespace nim_comp {

// Embedded offline SWF player for a non-layered Windows host with an STA message loop.
class FlashPlayer : public ui::Box {
public:
    enum class State { Empty, Loading, Ready, Error };
    struct SoundButtonOptions {
        std::wstring position = L"top-right";
        std::wstring style = L"icon";
        std::wstring background = L"#203b36";
        std::wstring foreground = L"#ffffff";
        int size = 36;
        int margin = 12;
        int radius = 18;
    };
    FlashPlayer();
    ~FlashPlayer() override;
    static ui::Control* CreateControl(const std::wstring& name);
    // Returns whether the request was accepted. Decoding and playback are asynchronous.
    // Relative paths (including XML src) are resolved from the application directory.
    bool LoadFile(const std::wstring& path);
    void Pause();
    void Resume();
    // Applies immediately to the current player and to later courses. Invalid options are rejected as a group.
    bool SetSoundButtonOptions(const SoundButtonOptions& options);
    const SoundButtonOptions& GetSoundButtonOptions() const { return sound_button_; }
    // URL query parameters (FlashVars) passed to the next SWF when it loads.
    void SetFlashVars(const std::wstring& parameters) { flash_vars_ = parameters; }
    State GetPlaybackState() const { return state_; }
    const std::wstring& GetError() const { return error_; }
    void SetAttribute(const std::wstring& name, const std::wstring& value) override;
    void SetWindow(ui::Window* window, ui::Box* parent, bool init = true) override;
    void SetPos(ui::UiRect rect) override;
    void SetVisible_(bool visible) override;
    void SetInternVisible(bool visible = true) override;
    void SetEnabled(bool enabled) override;

private:
    struct Browser;
    void Init() override;
    void Paint(ui::IRenderContext* render, const ui::UiRect& rect) override;
    void Start();
    void ShowError(const std::wstring& message);
    void SyncBounds();
    void ApplySoundButtonOptions();
    std::shared_ptr<Browser> browser_;
    ui::Label* status_;
    State state_ = State::Empty;
    std::wstring file_, error_;
    std::wstring flash_vars_;
    SoundButtonOptions sound_button_;
    bool paused_ = false;
};

} // namespace nim_comp
