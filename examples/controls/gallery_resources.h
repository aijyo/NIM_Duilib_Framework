#pragma once
#include <string>

namespace gallery
{
bool English();
bool Dark();
bool SetEnglish(bool english);
void SetDark(bool dark);
std::wstring Caption(const std::wstring &source);
} // namespace gallery
