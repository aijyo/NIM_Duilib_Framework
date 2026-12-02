#include "stdafx.h"
#include "color_picker.h"
#include "../flyout/flyout.h"
#include "../input_popup.h"
#include "../spin_box/spin_box.h"

namespace ui
{
namespace
{
void PaintSwatch(IRenderContext* render, UiRect rect, DWORD color)
{
	if (rect.GetWidth() <= 0 || rect.GetHeight() <= 0)
		return;
	if ((color >> 24) != 255) {
		render->DrawColor(rect, 0xffffffff);
		const int x = rect.left + rect.GetWidth() / 2;
		const int y = rect.top + rect.GetHeight() / 2;
		render->DrawColor(UiRect(rect.left, rect.top, x, y), 0xffd4d4d4);
		render->DrawColor(UiRect(x, y, rect.right, rect.bottom), 0xffd4d4d4);
	}
	render->DrawColor(rect, color);
	render->DrawRect(rect, 1, GlobalManager::GetTextColor(input_detail::kLine));
}

class SwatchButton : public Button
{
public:
	explicit SwatchButton(DWORD color) : m_color(color) { SetFixedHeight(DUI_LENGTH_STRETCH); }
	void SetColor(DWORD color) { m_color = color; Invalidate(); }
protected:
	void PaintText(IRenderContext* render) override {
		auto rc = GetPos();
		rc.Deflate(input_detail::Scaled(3), input_detail::Scaled(3));
		PaintSwatch(render, rc, m_color);
		if (IsFocused())
			render->DrawRect(GetPos(), input_detail::Scaled(2), GlobalManager::GetTextColor(input_detail::kAccent));
	}
private:
	DWORD m_color;
};

void AddCaption(HBox* row, const wchar_t* text)
{
	auto label = new Label;
	label->SetText(text);
	label->SetFixedWidth(82);
	label->SetFixedHeight(DUI_LENGTH_STRETCH);
	label->SetStateTextColor(kControlStateNormal, input_detail::kInk);
	label->SetTextStyle(DT_SINGLELINE | DT_VCENTER | DT_LEFT);
	row->Add(label);
}
}

struct ColorPicker::Popup
{
	Flyout flyout;
	RichEdit* hex = nullptr;
	SpinBox* alpha = nullptr;
	SwatchButton* preview = nullptr;
	Button* confirm = nullptr;
	DWORD draft = 0;
	bool syncing = false;
};

bool ColorPicker::ParseColor(const std::wstring& text, DWORD& color)
{
	if ((text.size() != 7 && text.size() != 9) || text[0] != L'#')
		return false;
	DWORD value = text.size() == 7 ? 0xff : 0;
	for (size_t i = 1; i < text.size(); ++i) {
		wchar_t c = text[i];
		unsigned digit;
		if (c >= L'0' && c <= L'9') digit = c - L'0';
		else if (c >= L'a' && c <= L'f') digit = c - L'a' + 10;
		else if (c >= L'A' && c <= L'F') digit = c - L'A' + 10;
		else return false;
		value = (value << 4) | digit;
	}
	color = value;
	return true;
}

std::wstring ColorPicker::FormatColor(DWORD color)
{
	wchar_t text[10];
	swprintf_s(text, L"#%08lX", color);
	return text;
}

ColorPicker::ColorPicker() : m_dwColor(0xff000000)
{
	input_detail::EnsurePalette();
	SetFixedHeight(32);
	SetFixedWidth(142);
	SetText(FormatColor(m_dwColor));
	SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	SetTextPadding(UiRect(32, 0, 4, 0));
	SetBorderSize(1);
	SetBorderRound(CSize(4, 4));
	SetBorderColor(input_detail::kLine);
	SetStateColor(kControlStateNormal, input_detail::kSurface);
	SetStateTextColor(kControlStateNormal, input_detail::kInk);
	SetCursorType(kCursorHand);
	AttachClick([this](EventArgs*) { Open(); return true; });
}

ColorPicker::~ColorPicker() = default;

void ColorPicker::PaintText(IRenderContext* render)
{
	Button::PaintText(render);
	auto rc = GetPos();
	int pad = input_detail::Scaled(5);
	int side = (std::min)(input_detail::Scaled(18), (std::min)(rc.GetWidth(), rc.GetHeight()) - 2 * pad);
	if (side <= 0) return;
	int y = rc.top + (rc.GetHeight() - side) / 2;
	PaintSwatch(render, UiRect(rc.left + pad, y, rc.left + pad + side, y + side), m_dwColor);
}

void ColorPicker::SetColor(DWORD color, bool notify)
{
	if (color == m_dwColor) return;
	m_dwColor = color;
	SetText(FormatColor(color));
	if (GetPopupHWND()) SetDraft(color, true);
	if (notify && GetWindow()) GetWindow()->SendNotify(this, kEventValueChange);
}

void ColorPicker::SetDraft(DWORD color, bool updateText)
{
	auto& p = *m_popup;
	p.syncing = true;
	p.draft = color;
	if (updateText) p.hex->SetText(FormatColor(color));
	p.alpha->SetValue(color >> 24, false);
	p.preview->SetColor(color);
	p.confirm->SetEnabled(true);
	p.syncing = false;
}

void ColorPicker::BuildPopup()
{
	m_popup.reset(new Popup);
	auto& p = *m_popup;
	auto panel = p.flyout.GetContent();
	panel->SetBkColor(input_detail::kSurface);
	panel->SetAttribute(L"padding", L"12,12,12,12");
	panel->SetAttribute(L"childmargin", L"8");
	if (!m_sPopupClass.empty()) input_detail::SetPartClass(panel, this, m_sPopupClass);

	auto palette = new ListBox(new VLayout);
	panel->Add(palette);
	palette->EnableScrollBar();
	const std::wstring colors = m_sPalette.empty() ?
		L"#186653|#2168A5|#6951A3|#C94952|#C16F17|#E8BA3D|#202A31|#FFFFFF" : m_sPalette;
	HBox* row = nullptr;
	int count = 0;
	for (size_t start = 0; start < colors.size();) {
		const auto end = colors.find(L'|', start);
		DWORD color;
		if (ParseColor(colors.substr(start, end - start), color)) {
			if (count % 8 == 0) {
				row = new HBox;
				row->SetFixedHeight(32);
				palette->Add(row);
			}
			auto button = new SwatchButton(color);
			button->SetFixedWidth(32);
			button->SetName(L"color_swatch_" + std::to_wstring(count++));
			button->SetToolTipText(FormatColor(color));
			button->AttachClick([this, color](EventArgs*) { SetDraft(color, true); return true; });
			row->Add(button);
		}
		if (end == std::wstring::npos) break;
		start = end + 1;
	}
	int paletteHeight = count > 8 ? 64 : 32;
	palette->SetFixedHeight(paletteHeight);
	p.flyout.SetPopupSize(312, 146 + paletteHeight);

	auto hexRow = new HBox;
	hexRow->SetFixedHeight(32);
	hexRow->SetAttribute(L"childmargin", L"6");
	panel->Add(hexRow);
	AddCaption(hexRow, L"HEX");
	p.hex = new RichEdit;
	p.hex->SetName(L"color_hex");
	p.hex->SetAttribute(L"multiline", L"false");
	p.hex->SetWantTab(false);
	p.hex->SetNeedReturnMsg(true);
	p.hex->SetAttribute(L"normaltextcolor", input_detail::kInk);
	p.hex->SetAttribute(L"align", L"left,vcenter");
	p.hex->SetAttribute(L"padding", L"6,0,4,0");
	p.hex->SetBorderColor(input_detail::kLine);
	p.hex->SetBorderSize(1);
	p.hex->SetToolTipText(L"#RRGGBB / #AARRGGBB");
	hexRow->Add(p.hex);
	p.preview = new SwatchButton(0);
	p.preview->SetFixedWidth(38);
	p.preview->SetEnabled(false);
	hexRow->Add(p.preview);

	auto alphaRow = new HBox;
	alphaRow->SetFixedHeight(32);
	alphaRow->SetAttribute(L"childmargin", L"6");
	panel->Add(alphaRow);
	AddCaption(alphaRow, L"不透明度");
	p.alpha = new SpinBox;
	p.alpha->SetName(L"color_alpha");
	p.alpha->SetRange(0, 255);
	p.alpha->SetMouseWheelEnabled(false);
	alphaRow->Add(p.alpha);

	auto actions = new HBox;
	actions->SetFixedHeight(32);
	actions->SetAttribute(L"childmargin", L"8");
	panel->Add(actions);
	actions->Add(new Control);
	auto cancel = new Button;
	p.confirm = new Button;
	for (auto button : {cancel, p.confirm}) {
		button->SetFixedWidth(70);
		button->SetFixedHeight(DUI_LENGTH_STRETCH);
		button->SetStateColor(kControlStateNormal, input_detail::kMist);
		button->SetStateTextColor(kControlStateNormal, input_detail::kAccent);
		button->SetBorderRound(CSize(4, 4));
		if (!m_sButtonClass.empty()) input_detail::SetPartClass(button, this, m_sButtonClass);
		actions->Add(button);
	}
	cancel->SetName(L"color_cancel");
	cancel->SetText(L"取消");
	p.confirm->SetName(L"color_apply");
	p.confirm->SetText(L"确定");
	cancel->AttachClick([this](EventArgs*) { Close(); return true; });
	p.confirm->AttachClick([this](EventArgs*) { Confirm(); return true; });
	p.hex->AttachReturn([this](EventArgs*) { Confirm(); return true; });
	p.hex->AttachTextChange([this](EventArgs*) {
		auto& p = *m_popup;
		if (!p.syncing) {
			DWORD color;
			if (ParseColor(p.hex->GetText(), color)) SetDraft(color, false);
			else p.confirm->SetEnabled(false);
		}
		return true;
	});
	p.alpha->AttachValueChange([this](EventArgs*) {
		auto& p = *m_popup;
		if (!p.syncing) SetDraft((p.draft & 0xffffff) | (DWORD(p.alpha->GetIntValue()) << 24), true);
		return true;
	});
}

void ColorPicker::Confirm()
{
	DWORD color;
	if (!ParseColor(m_popup->hex->GetText(), color)) return;
	auto alive = GetWeakFlag();
	Close();
	if (!alive.expired()) SetColor(color, true);
}

bool ColorPicker::Open()
{
	if (!IsEnabled() || !IsVisible() || !GetWindow()) return false;
	if (GetPopupHWND()) return true;
	if (!m_popup) BuildPopup();
	if (!m_popup->flyout.ShowAt(this)) return false;
	SetDraft(m_dwColor, true);
	m_popup->hex->SetFocus();
	return true;
}

void ColorPicker::Close() { if (m_popup) m_popup->flyout.Close(); }
HWND ColorPicker::GetPopupHWND() const { return m_popup ? m_popup->flyout.GetPopupHWND() : nullptr; }

void ColorPicker::SetVisible_(bool visible)
{
	if (!visible) Close();
	Button::SetVisible_(visible);
}

void ColorPicker::SetInternVisible(bool visible)
{
	if (!visible) Close();
	Button::SetInternVisible(visible);
}

void ColorPicker::SetEnabled(bool enabled)
{
	if (!enabled) Close();
	Button::SetEnabled(enabled);
}

void ColorPicker::SetWindow(Window* window, Box* parent, bool init)
{
	if (m_popup && window != GetWindow()) Close();
	Button::SetWindow(window, parent, init);
}

void ColorPicker::SetAttribute(const std::wstring& name, const std::wstring& value)
{
	if (name == L"value") {
		DWORD color;
		if (ParseColor(value, color)) SetColor(color);
	} else if (name == L"palette" || name == L"popupclass" || name == L"buttonclass") {
		Close();
		m_popup.reset();
		if (name == L"palette") m_sPalette = value;
		else if (name == L"popupclass") m_sPopupClass = value;
		else m_sButtonClass = value;
	} else Button::SetAttribute(name, value);
}

}
