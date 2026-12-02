#include "stdafx.h"
#include "hot_key_box.h"
#include "base/util/string_util.h"
#include "../input_popup.h"

namespace ui
{
namespace
{
struct KeyName
{
	UINT key;
	const wchar_t* name;
};

const KeyName modifiers[] = {
	{ MOD_CONTROL, L"Ctrl" }, { MOD_ALT, L"Alt" }, { MOD_SHIFT, L"Shift" }, { MOD_WIN, L"Win" }
};

const KeyName namedKeys[] = {
	{ VK_MBUTTON, L"Middle" }, { VK_XBUTTON1, L"XButton1" }, { VK_XBUTTON2, L"XButton2" },
	{ VK_CAPITAL, L"CapsLock" }, { VK_NUMLOCK, L"NumLock" },
	{ VK_SCROLL, L"ScrollLock" }, { VK_APPS, L"Apps" }, { VK_OEM_102, L"NonUSBackslash" },
	{ VK_RETURN, L"Enter" }, { VK_SPACE, L"Space" }, { VK_BACK, L"Backspace" },
	{ VK_DELETE, L"Delete" }, { VK_INSERT, L"Insert" }, { VK_HOME, L"Home" }, { VK_END, L"End" },
	{ VK_PRIOR, L"PageUp" }, { VK_NEXT, L"PageDown" }, { VK_LEFT, L"Left" }, { VK_UP, L"Up" },
	{ VK_RIGHT, L"Right" }, { VK_DOWN, L"Down" }, { VK_PAUSE, L"Pause" },
	{ VK_SNAPSHOT, L"PrintScreen" }, { VK_ADD, L"NumAdd" }, { VK_SUBTRACT, L"NumSubtract" },
	{ VK_MULTIPLY, L"NumMultiply" }, { VK_DIVIDE, L"NumDivide" }, { VK_DECIMAL, L"NumDecimal" },
	{ VK_OEM_PLUS, L"Plus" }, { VK_OEM_MINUS, L"Minus" }, { VK_OEM_COMMA, L"Comma" },
	{ VK_OEM_PERIOD, L"Period" }, { VK_OEM_1, L"Semicolon" }, { VK_OEM_2, L"Slash" },
	{ VK_OEM_3, L"Grave" }, { VK_OEM_4, L"LeftBracket" }, { VK_OEM_5, L"Backslash" },
	{ VK_OEM_6, L"RightBracket" }, { VK_OEM_7, L"Quote" }
};

// Persist the names consumed by the WPF application's settings loader.
const KeyName storageAliases[] = {
	{ VK_ADD, L"NUMPADADD" }, { VK_SUBTRACT, L"NUMPADSUBTRACT" }, { VK_MULTIPLY, L"NUMPADMULTIPLY" },
	{ VK_DIVIDE, L"NUMPADDIVIDE" }, { VK_DECIMAL, L"NUMPADDECIMAL" }, { VK_OEM_PLUS, L"EQUAL" },
	{ VK_OEM_4, L"LBRACKET" }, { VK_OEM_6, L"RBRACKET" }, { VK_OEM_7, L"APOSTROPHE" }
};

std::wstring FormatKey(UINT key)
{
	if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9'))
		return std::wstring(1, static_cast<wchar_t>(key));
	if (key >= VK_F1 && key <= VK_F24)
		return L"F" + std::to_wstring(key - VK_F1 + 1);
	if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
		return L"Num" + std::to_wstring(key - VK_NUMPAD0);
	for (const auto& item : namedKeys)
		if (key == item.key) return item.name;
	return {};
}

UINT ParseKey(const std::wstring& text)
{
	const wchar_t first = text.empty() ? 0 : towupper(text[0]);
	if (text.size() == 1 && ((first >= L'A' && first <= L'Z') || (first >= L'0' && first <= L'9')))
		return first;
	if (first == L'F' && (text.size() == 2 || text.size() == 3)) {
		const int number = _wtoi(text.c_str() + 1);
		if (number >= 1 && number <= 24 && text.substr(1) == std::to_wstring(number))
			return VK_F1 + number - 1;
	}
	if (text.size() == 4 && !_wcsnicmp(text.c_str(), L"Num", 3) && text[3] >= L'0' && text[3] <= L'9')
		return VK_NUMPAD0 + text[3] - L'0';
	if (text.size() == 7 && !_wcsnicmp(text.c_str(), L"NUMPAD", 6) && text[6] >= L'0' && text[6] <= L'9')
		return VK_NUMPAD0 + text[6] - L'0';
	for (const auto& item : storageAliases)
		if (!_wcsicmp(item.name, text.c_str())) return item.key;
	for (const auto& item : namedKeys)
		if (!_wcsicmp(item.name, text.c_str())) return item.key;
	return 0;
}

std::wstring FormatModifiers(UINT mask)
{
	std::wstring text;
	for (const auto& item : modifiers) {
		if (mask & item.key) {
			text += item.name;
			text += L'+';
		}
	}
	return text;
}

// Right-hand modifier state occupies the high nibble so releasing one side
// preserves the other. Fold the nibbles when committing or comparing a chord.
UINT ModifierBit(UINT key, LPARAM data)
{
	switch (key) {
	case VK_CONTROL: return (data & (1L << 24)) ? MOD_CONTROL << 4 : MOD_CONTROL;
	case VK_MENU: return (data & (1L << 24)) ? MOD_ALT << 4 : MOD_ALT;
	case VK_SHIFT: return ((data >> 16) & 0xff) == 0x36 ? MOD_SHIFT << 4 : MOD_SHIFT;
	case VK_LCONTROL: return MOD_CONTROL;
	case VK_RCONTROL: return MOD_CONTROL << 4;
	case VK_LMENU: return MOD_ALT;
	case VK_RMENU: return MOD_ALT << 4;
	case VK_LSHIFT: return MOD_SHIFT;
	case VK_RSHIFT: return MOD_SHIFT << 4;
	case VK_LWIN: return MOD_WIN;
	case VK_RWIN: return MOD_WIN << 4;
	default: return 0;
	}
}

bool IsMouseKey(UINT key)
{
	return key == VK_MBUTTON || key == VK_XBUTTON1 || key == VK_XBUTTON2;
}

bool ParseChord(const std::wstring& value, UINT& key, UINT& mask)
{
	const std::wstring text = nbase::StringTrim(value.c_str());
	if (text.empty()) {
		key = mask = 0;
		return true;
	}
	mask = 0;
	size_t start = 0;
	for (size_t end = text.find(L'+'); end != std::wstring::npos; end = text.find(L'+', start)) {
		const auto token = nbase::StringTrim(text.substr(start, end - start).c_str());
		UINT bit = 0;
		for (const auto& item : modifiers)
			if (!_wcsicmp(token.c_str(), item.name)) bit = item.key;
		if (!bit || (mask & bit)) return false;
		mask |= bit;
		start = end + 1;
	}
	key = ParseKey(nbase::StringTrim(text.c_str() + start));
	if (!key || (!mask && (key == VK_DELETE || key == VK_BACK))) return false;
	return true;
}

UINT PressedModifiers()
{
	UINT held = 0;
	for (UINT key : { VK_LCONTROL, VK_RCONTROL, VK_LMENU, VK_RMENU, VK_LSHIFT, VK_RSHIFT, VK_LWIN, VK_RWIN }) {
		if (::GetKeyState(key) < 0)
			held |= ModifierBit(key, 0);
	}
	return held;
}

UINT FoldModifiers(UINT held)
{
	return (held | (held >> 4)) & 0xf;
}
}

HotKeyBox::HotKeyBox() : m_sPrompt(L"按下快捷键")
{
	SetFixedWidth(156);
	SetFixedHeight(32);
	SetMouseEnabled(true);
	SetTextStyle(DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
	SetTextPadding(UiRect(8, 0, 8, 0));
	SetBorderSize(1);
	SetBorderRound(CSize(4, 4));
	SetBorderColor(input_detail::SkinColor(input_detail::kLine));
	m_sFocusColor = input_detail::SkinColor(input_detail::kAccent);
	SetBkColor(input_detail::SkinColor(input_detail::kSurface));
	SetStateTextColor(kControlStateNormal, input_detail::SkinColor(input_detail::kInk));
	SetText(m_sPrompt);
}

void HotKeyBox::Paint(IRenderContext* render, const UiRect& rect)
{
	input_detail::EnsurePalette();
	Label::Paint(render, rect);
}

HotKeyBox::~HotKeyBox()
{
	if (m_pFilterWindow) m_pFilterWindow->RemoveMessageFilter(this);
}

bool HotKeyBox::MatchesKey(WPARAM key) const
{
	return m_uKey && m_uKey == key && m_uModifiers == FoldModifiers(PressedModifiers());
}

bool HotKeyBox::NormalizeValue(const std::wstring& value, std::wstring& canonical)
{
	return NormalizeValue(value, canonical, false);
}

bool HotKeyBox::NormalizeValue(const std::wstring& value, std::wstring& canonical, bool allowMouse)
{
	UINT key, mask;
	if (!ParseChord(value, key, mask) || (!allowMouse && IsMouseKey(key))) return false;
	canonical = FormatModifiers(mask) + FormatKey(key);
	return true;
}

bool HotKeyBox::SetValue(const std::wstring& value, bool notify)
{
	UINT key, mask;
	if (!ParseChord(value, key, mask) || (!m_bCaptureMouse && IsMouseKey(key))) return false;
	Commit(key, mask, notify);
	return true;
}

bool HotKeyBox::SetStorageValue(const std::wstring& value, bool notify)
{
	UINT key, mask;
	if (!ParseChord(value, key, mask)) return false;
	Commit(key, mask, notify);
	return true;
}

std::wstring HotKeyBox::GetStorageValue() const
{
	if (!m_uKey) return {};
	std::wstring prefix;
	for (const auto& mod : { KeyName{ MOD_CONTROL, L"CTRL+" }, KeyName{ MOD_SHIFT, L"SHIFT+" },
	                         KeyName{ MOD_ALT, L"ALT+" }, KeyName{ MOD_WIN, L"WIN+" } }) {
		if (m_uModifiers & mod.key) prefix += mod.name;
	}
	if (m_uKey >= VK_NUMPAD0 && m_uKey <= VK_NUMPAD9)
		return prefix + L"NUMPAD" + std::to_wstring(m_uKey - VK_NUMPAD0);
	for (const auto& alias : storageAliases)
		if (m_uKey == alias.key) return prefix + alias.name;
	auto token = FormatKey(m_uKey);
	for (auto& letter : token) letter = static_cast<wchar_t>(towupper(letter));
	return prefix + token;
}

void HotKeyBox::Clear(bool notify)
{
	Commit(0, 0, notify);
}

void HotKeyBox::Commit(UINT key, UINT mask, bool notify)
{
	const bool changed = key != m_uKey || mask != m_uModifiers;
	if (!changed && !m_bPreview) return;
	if (changed) {
		const std::wstring name = FormatKey(key);
		if (key && name.empty()) return;
		m_sValue = FormatModifiers(mask) + name;
		m_uKey = key;
		m_uModifiers = mask;
	}
	m_bPreview = false;
	SetText(key ? m_sValue : m_sPrompt);
	if (changed && notify && GetWindow())
		GetWindow()->SendNotify(this, kEventValueChange, key, mask);
}

void HotKeyBox::StopRecording()
{
	if (m_pFilterWindow) {
		m_pFilterWindow->RemoveMessageFilter(this);
		m_pFilterWindow = nullptr;
	}
	m_uPressed = 0;
	Commit(m_uKey, m_uModifiers, false);
}

void HotKeyBox::SetWindow(Window* window)
{
	if (window != GetWindow()) StopRecording();
	PlaceHolder::SetWindow(window);
}

void HotKeyBox::SetWindow(Window* window, Box* parent, bool init)
{
	if (window != GetWindow() || parent != GetParent()) StopRecording();
	Label::SetWindow(window, parent, init);
}

void HotKeyBox::SetEnabled(bool enabled)
{
	Label::SetEnabled(enabled);
	UpdateRecording();
}

void HotKeyBox::SetKeyboardEnabled(bool enabled)
{
	Label::SetKeyboardEnabled(enabled);
	UpdateRecording();
}

void HotKeyBox::UpdateRecording()
{
	if (!IsFocused() || !IsEnabled() || !IsKeyboardEnabled() || !GetWindow()) {
		StopRecording();
	} else if (!m_pFilterWindow) {
		m_pFilterWindow = GetWindow();
		m_pFilterWindow->AddMessageFilter(this);
		m_uPressed = PressedModifiers();
	}
}

void HotKeyBox::HandleMessage(EventArgs& event)
{
	Label::HandleMessage(event);
	if (event.Type == kEventInternalSetFocus || event.Type == kEventInternalKillFocus)
		UpdateRecording();
}

LRESULT HotKeyBox::MessageHandler(UINT msg, WPARAM key, LPARAM data, BOOL& handled)
{
	handled = FALSE;
	if (!IsEnabled() || !IsVisible() || !IsKeyboardEnabled() || GetWindow()->GetFocus() != this)
		return 0;
	if (m_bCaptureMouse && (msg == WM_MBUTTONDOWN || msg == WM_MBUTTONUP ||
	                       msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP)) {
		const POINT pt = { GET_X_LPARAM(data), GET_Y_LPARAM(data) };
		if (GetWindow()->FindControl(pt) != this) return 0;
		const UINT button = (msg == WM_MBUTTONDOWN || msg == WM_MBUTTONUP) ? VK_MBUTTON :
		                    GET_XBUTTON_WPARAM(key) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2;
		handled = TRUE;
		if (msg == WM_MBUTTONDOWN || msg == WM_XBUTTONDOWN)
			Commit(button, FoldModifiers(m_uPressed | PressedModifiers()), true);
		return TRUE;
	}
	if (msg == WM_KILLFOCUS) {
		m_uPressed = 0;
		Commit(m_uKey, m_uModifiers, false);
		return 0;
	}
	if (msg == WM_SETFOCUS) {
		m_uPressed = PressedModifiers();
		return 0;
	}
	if (msg == WM_CHAR || msg == WM_SYSCHAR || msg == WM_DEADCHAR || msg == WM_SYSDEADCHAR) {
		handled = TRUE;
		return 0;
	}
	const bool down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
	if ((!down && msg != WM_KEYUP && msg != WM_SYSKEYUP) || key == VK_TAB) return 0;
	handled = TRUE;
	if (down && (data & (1L << 30))) return 0;
	const UINT bit = ModifierBit(static_cast<UINT>(key), data);
	if (bit) {
		if (down) m_uPressed |= bit;
		else m_uPressed &= ~bit;
		if (m_uPressed && (down || m_bPreview)) {
			m_bPreview = true;
			SetText(FormatModifiers(FoldModifiers(m_uPressed)));
		} else {
			Commit(m_uKey, m_uModifiers, false);
		}
		return 0;
	}
	if (!down) return 0;
	const UINT mask = FoldModifiers(m_uPressed);
	if (key == VK_ESCAPE)
		Commit(m_uKey, m_uModifiers, false);
	else if (!mask && (key == VK_DELETE || key == VK_BACK))
		Clear();
	else if (key)
		Commit(static_cast<UINT>(key), mask, true);
	return 0;
}

void HotKeyBox::PaintBorder(IRenderContext* render)
{
	const bool focused = IsFocused() && !m_sFocusColor.empty();
	if (focused) m_sFocusColor.swap(m_strBorderColor);
	Label::PaintBorder(render);
	if (focused) m_sFocusColor.swap(m_strBorderColor);
}

void HotKeyBox::SetAttribute(const std::wstring& name, const std::wstring& value)
{
	if (name == L"value") SetValue(value);
	else if (name == L"storagevalue") SetStorageValue(value);
	else if (name == L"capturemouse") SetCaptureMouse(value == L"true");
	else if (name == L"focusbordercolor") {
		m_sFocusColor = !value.empty() && value.front() == L'#' ? input_detail::SkinColor(value) : value;
		Invalidate();
	}
	else if (name == L"prompttext") {
		m_sPrompt = value;
		if (!m_uKey && !m_bPreview) SetText(m_sPrompt);
	} else Label::SetAttribute(name, value);
}

} // namespace ui
