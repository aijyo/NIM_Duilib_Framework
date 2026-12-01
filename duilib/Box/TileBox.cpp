#include "stdafx.h"
#include "TileBox.h"

namespace ui
{

namespace
{
int MeasureTileHeight(Control* control, int columnWidth, int childMargin)
{
	UiRect margin = control->GetMargin();
	int width = columnWidth - margin.left - margin.right - 2 * (childMargin / 2);
	width = max(width, control->GetMinWidth());
	if (control->GetMaxWidth() >= 0) width = min(width, control->GetMaxWidth());

	int height = control->EstimateSize(CSize(width, 9999)).cy;
	height = max(height, control->GetMinHeight());
	height = min(height, control->GetMaxHeight());
	return max(0, height) + margin.top + margin.bottom;
}
}

TileLayout::TileLayout() : m_nColumns(1), m_szItem(0, 0)
{

}

CSize TileLayout::ArrangeChild(const std::vector<Control*>& items, UiRect rc)
{
	// Position the elements
	if( m_szItem.cx > 0 ) m_nColumns = (rc.right - rc.left) / m_szItem.cx;
	if( m_nColumns < 1 ) m_nColumns = 1;

	int cyNeeded = 0;
	int cxWidth = rc.GetWidth() / m_nColumns;
	int deviation = rc.GetWidth() - cxWidth * m_nColumns;
	int tmpDeviation = deviation;
	int cyHeight = 0;
	int iCount = 0;
	CPoint ptTile(rc.left, rc.top);
	int iPosX = rc.left;

	for( auto it = items.begin(); it != items.end(); it++ ) {
		auto pControl = *it;
		if( !pControl->IsVisible() ) continue;
		if( pControl->IsFloat() ) {
			SetFloatPos(pControl, rc);
			continue;
		}

		// Determine size
		UiRect rcTile(ptTile.x, ptTile.y, ptTile.x + cxWidth, ptTile.y);
		if (tmpDeviation > 0) {
			rcTile.right += 1;
			tmpDeviation--;
		}
		if( (iCount % m_nColumns) == 0 )
		{
			int column = 0;
			for (auto it2 = it; it2 != items.end() && column < m_nColumns; ++it2) {
				Control* child = *it2;
				if (!child->IsVisible() || child->IsFloat()) continue;

				int columnWidth = cxWidth + (column < deviation ? 1 : 0);
				int height = MeasureTileHeight(child, columnWidth, m_iChildMargin);
				cyHeight = max(cyHeight, height);
				++column;
			}
		}

		UiRect rcMargin = pControl->GetMargin();
		UiRect newRcTile = rcTile;
		newRcTile.left += rcMargin.left + m_iChildMargin / 2;
		newRcTile.right -= rcMargin.right + m_iChildMargin / 2;
			
		// Set position
		newRcTile.top = ptTile.y + rcMargin.top;
		newRcTile.bottom = ptTile.y + cyHeight - rcMargin.bottom;
		cyNeeded = ptTile.y + cyHeight - rc.top;

		CSize szAvailable(newRcTile.right - newRcTile.left, newRcTile.bottom - newRcTile.top);
		CSize szTile = pControl->EstimateSize(szAvailable);
		if( szTile.cx == DUI_LENGTH_STRETCH ) szTile.cx = szAvailable.cx;
		if( szTile.cy == DUI_LENGTH_STRETCH ) szTile.cy = szAvailable.cy;
		if( szTile.cx < pControl->GetMinWidth() ) szTile.cx = pControl->GetMinWidth();
		if( pControl->GetMaxWidth() >= 0 && szTile.cx > pControl->GetMaxWidth() ) szTile.cx = pControl->GetMaxWidth();
		if( szTile.cy < pControl->GetMinHeight() ) szTile.cy = pControl->GetMinHeight();
		if( szTile.cy > pControl->GetMaxHeight() ) szTile.cy = pControl->GetMaxHeight();
		UiRect rcPos((newRcTile.left + newRcTile.right - szTile.cx) / 2, (newRcTile.top + newRcTile.bottom - szTile.cy) / 2,
			(newRcTile.left + newRcTile.right - szTile.cx) / 2 + szTile.cx, (newRcTile.top + newRcTile.bottom - szTile.cy) / 2 + szTile.cy);
		pControl->SetPos(rcPos);

		if( (++iCount % m_nColumns) == 0 ) {
			ptTile.x = iPosX;
			ptTile.y += cyHeight + m_iChildMargin;
			cyHeight = 0;
			tmpDeviation = deviation;
		}
		else {
			ptTile.x += rcTile.GetWidth();
		}
	}

	CSize size(rc.right - rc.left, cyNeeded);
	return size;
}

CSize TileLayout::AjustSizeByChild(const std::vector<Control*>& items, CSize szAvailable)
{
	CSize size = m_pOwner->Control::EstimateSize(szAvailable);
	size.cy = m_rcPadding.top + m_rcPadding.bottom;

	int width = szAvailable.cx;
	if (m_pOwner->GetFixedWidth() >= 0)
		width = m_pOwner->GetFixedWidth() - m_rcPadding.left - m_rcPadding.right;
	width = max(0, width);
	if (m_szItem.cx > 0) m_nColumns = max(1, width / m_szItem.cx);
	int columnWidth = width / m_nColumns;
	int deviation = width % m_nColumns;
	int rowHeight = 0;
	int count = 0;
	for (Control* child : items) {
		if (!child->IsVisible() || child->IsFloat()) continue;
		int column = count % m_nColumns;
		if (column == 0 && count > 0) {
			size.cy += rowHeight + m_iChildMargin;
			rowHeight = 0;
		}
		int height = MeasureTileHeight(child, columnWidth + (column < deviation ? 1 : 0), m_iChildMargin);
		rowHeight = max(rowHeight, height);
		++count;
	}
	size.cy += rowHeight;

	return size;
}

bool TileLayout::SetAttribute(const std::wstring& strName, const std::wstring& strValue)
{
	bool hasAttribute = true;
	if( strName == _T("itemsize") ) {
		CSize szItem;
		LPTSTR pstr = NULL;
		szItem.cx = _tcstol(strValue.c_str(), &pstr, 10);  ASSERT(pstr);    
		szItem.cy = _tcstol(pstr + 1, &pstr, 10);   ASSERT(pstr);     
		SetItemSize(szItem);
	}
	else if( strName == _T("columns")) 
	{
		SetColumns(_ttoi(strValue.c_str()));
	}
	else 
	{
		hasAttribute = Layout::SetAttribute(strName, strValue);
	}

	return hasAttribute;
}

CSize TileLayout::GetItemSize() const
{
	return m_szItem;
}

void TileLayout::SetItemSize(CSize szItem)
{
	DpiManager::GetInstance()->ScaleSize(szItem);
	if( m_szItem.cx != szItem.cx || m_szItem.cy != szItem.cy ) {
		m_szItem = szItem;
		m_pOwner->Arrange();
	}
}

int TileLayout::GetColumns() const
{
	return m_nColumns;
}

void TileLayout::SetColumns(int nCols)
{
	if( nCols <= 0 ) return;
	m_nColumns = nCols;
	m_pOwner->Arrange();
}

TileBox::TileBox() : Box(new TileLayout())
{

}

}
