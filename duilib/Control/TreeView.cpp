#include "StdAfx.h"
#include "TreeView.h"
#include <algorithm>

namespace ui
{
namespace
{

int TreeScale(int logical)
{
	return DpiManager::GetInstance()->ScaleInt(logical);
}

void AddRoundRect(IPath* path, const UiRect& rc, int radius)
{
	if (!path || rc.GetWidth() <= 0 || rc.GetHeight() <= 0) return;
	const int maxRadius = (std::min)(rc.GetWidth(), rc.GetHeight()) / 2;
	const int r = (std::max)(0, (std::min)(radius, maxRadius));
	if (r <= 0) {
		path->AddRect(rc);
		return;
	}
	const int d = r * 2;
	path->AddArc(rc.left, rc.top, d, d, 180.0f, 90.0f);
	path->AddArc(rc.right - d, rc.top, d, d, 270.0f, 90.0f);
	path->AddArc(rc.right - d, rc.bottom - d, d, d, 0.0f, 90.0f);
	path->AddArc(rc.left, rc.bottom - d, d, d, 90.0f, 90.0f);
	path->CloseFigure();
}

std::wstring MakeDestModify(const UiRect& itemRect, const UiRect& targetRect)
{
	return StringHelper::Printf(L"destscale='false' dest='%d,%d,%d,%d'",
		targetRect.left - itemRect.left,
		targetRect.top - itemRect.top,
		targetRect.right - itemRect.left,
		targetRect.bottom - itemRect.top);
}

} // namespace

TreeNode::TreeNode() :
	m_iDepth(ROOT_NODE_DEPTH),
	m_bExpand(true),
	m_pTreeView(nullptr),
	m_pParentTreeNode(nullptr),
	m_aTreeNodes(),
	m_checkState(TreeCheckState::Unchecked),
	m_checkableOverride(-1),
	m_bExplicitCheckState(false),
	m_bHasCustomClass(false),
	m_bClickBound(false),
	m_bCheckBoxHot(false),
	m_bExpandHot(false),
	m_pressedPart(kHitNone),
	m_iBaseLeftPadding(0),
	m_bHasBasePadding(false)
{
}

TreeNode::~TreeNode()
{
	// Attached nodes are owned by the flat ListBox. A detached subtree owns
	// its children until it is inserted into a tree.
	if (!m_pTreeView) {
		for (TreeNode* child : m_aTreeNodes) {
			child->SetParentNode(nullptr);
			if (IsAutoDestroy()) delete child;
		}
	}
}

bool TreeNode::IsVisible() const
{
	return ListContainerElement::IsVisible()
		&& (!m_pParentTreeNode || (m_pParentTreeNode && m_pParentTreeNode->IsExpand() && m_pParentTreeNode->IsVisible()));
}

void TreeNode::SetInternVisible(bool bVisible)
{
	Control::SetInternVisible(bVisible);
	if (m_items.empty()) return;

	for (auto it = m_items.begin(); it != m_items.end(); ++it)
	{
		auto pControl = *it;
		pControl->SetInternVisible(Control::IsVisible());
	}
}

void TreeNode::SetWindow(Window* pManager, Box* pParent, bool bInit)
{
	if (m_pTreeView == nullptr) {
		for (auto it = m_aTreeNodes.begin(); it != m_aTreeNodes.end(); ++it)
		{
			(*it)->SetWindow(pManager, nullptr, false);
		}
	}

	ListContainerElement::SetWindow(pManager, pParent, bInit);
}

bool TreeNode::Add(Control* pControl)
{
	if (auto* childNode = dynamic_cast<TreeNode*>(pControl)) {
		return AddChildNode(childNode);
	}
	return ListContainerElement::Add(pControl);
}

void TreeNode::SetAttribute(const std::wstring& strName, const std::wstring& strValue)
{
	if (strName == _T("checked")) {
		SetChecked(strValue == _T("true"), false);
	}
	else if (strName == _T("checkstate")) {
		if (strValue == _T("checked")) SetCheckState(TreeCheckState::Checked, false);
		else if (strValue == _T("indeterminate")) SetCheckState(TreeCheckState::Indeterminate, false);
		else SetCheckState(TreeCheckState::Unchecked, false);
	}
	else if (strName == _T("expanded") || strName == _T("expand")) {
		SetExpand(strValue == _T("true"));
	}
	else if (strName == _T("checkable")) {
		SetCheckable(strValue == _T("true"));
	}
	else {
		if (strName == _T("class")) {
			m_bHasCustomClass = true;
		}
		ListContainerElement::SetAttribute(strName, strValue);
	}
}

void TreeNode::SetTreeView(TreeView* pTreeView)
{
	m_pTreeView = pTreeView;
}

bool TreeNode::OnClickItem(EventArgs* pMsg)
{
	TreeNode* pItem = static_cast<TreeNode*>(pMsg->pSender);
	if (pItem && (!pItem->m_pTreeView || pItem->m_pTreeView->IsExpandOnClick())) {
		pItem->SetExpand(!pItem->IsExpand());
	}
	return true;
}

TreeNode* TreeNode::GetParentNode()
{
	return m_pParentTreeNode;
}

void TreeNode::SetParentNode(TreeNode* pParentTreeNode)
{
	m_pParentTreeNode = pParentTreeNode;
}

bool TreeNode::AddChildNode(TreeNode* pTreeNode)
{
	return AddChildNodeAt(pTreeNode, GetChildNodeCount());
}

int TreeNode::AttachSubtreeToTreeView(TreeView* pTreeView, int depth, int insertIndex)
{
	m_iDepth = depth;
	m_pTreeView = pTreeView;
	if (!pTreeView->GetNodeClass().empty() && !m_bHasCustomClass) {
		if (!GetWindow() && pTreeView->GetWindow()) {
			PlaceHolder::SetWindow(pTreeView->GetWindow());
		}
		SetClass(pTreeView->GetNodeClass());
	}
	if (!m_bHasBasePadding) {
		m_iBaseLeftPadding = m_pLayout->GetPadding().left;
		m_bHasBasePadding = true;
	}
	if (!m_bClickBound) {
		OnEvent[kEventClick] += nbase::Bind(&TreeNode::OnClickItem, this, std::placeholders::_1);
		m_bClickBound = true;
	}
	UpdateNodeLayoutPadding();

	pTreeView->ListBox::AddAt(this, insertIndex);
	int nextIndex = insertIndex + 1;
	for (TreeNode* child : m_aTreeNodes) {
		child->SetParentNode(this);
		nextIndex = child->AttachSubtreeToTreeView(pTreeView, depth + 1, nextIndex);
	}
	return nextIndex;
}

bool TreeNode::AddChildNodeAt(TreeNode* pTreeNode, std::size_t iIndex)
{
	if (!pTreeNode || pTreeNode->GetParentNode() || pTreeNode->GetTreeView() || iIndex > m_aTreeNodes.size()) return false;
	for (TreeNode* parent = this; parent; parent = parent->GetParentNode()) {
		if (parent == pTreeNode) return false;
	}
	m_aTreeNodes.insert(m_aTreeNodes.begin() + iIndex, pTreeNode);
	pTreeNode->SetParentNode(this);

	if (m_pTreeView == nullptr) {
		pTreeNode->m_iDepth = m_iDepth + 1;
		return true;
	}

	int nodeIndex = -1;
	if (m_iDepth != ROOT_NODE_DEPTH) {
		nodeIndex = GetIndex();
	}

	std::size_t nGlobalIndex = iIndex;
	for (std::size_t i = 0; i < iIndex; i++)
	{
		nGlobalIndex += m_aTreeNodes[i]->GetDescendantNodeCount();
	}

	pTreeNode->AttachSubtreeToTreeView(m_pTreeView, m_iDepth + 1, static_cast<int>(nodeIndex + nGlobalIndex + 1));

	if (m_pTreeView->IsCascadeCheck()) {
		pTreeNode->SyncInitialCheckSubtree();
		if (m_iDepth != ROOT_NODE_DEPTH) {
			UpdateCheckStateFromChildren();
			UpdateAncestorsCheckState();
		}
	}
	Invalidate();
	return true;
}

bool TreeNode::RemoveChildNodeAt(std::size_t iIndex)
{
	if (iIndex >= m_aTreeNodes.size()) {
		return false;
	}

	TreeNode* pTreeNode = m_aTreeNodes[iIndex];
	m_aTreeNodes.erase(m_aTreeNodes.begin() + iIndex);

	pTreeNode->SetParentNode(nullptr);
	if (!m_pTreeView) {
		if (IsAutoDestroy()) delete pTreeNode;
		return true;
	}
	bool ok = pTreeNode->RemoveSelf();
	if (m_pTreeView && m_pTreeView->IsCascadeCheck() && m_iDepth != ROOT_NODE_DEPTH) {
		UpdateCheckStateFromChildren();
		UpdateAncestorsCheckState();
	}
	Invalidate();
	return ok;
}

bool TreeNode::RemoveChildNode(TreeNode* pTreeNode)
{
	auto it = std::find(m_aTreeNodes.begin(), m_aTreeNodes.end(), pTreeNode);
	if (it == m_aTreeNodes.end()) {
		return false;
	}

	std::size_t iIndex = static_cast<std::size_t>(it - m_aTreeNodes.begin());
	return RemoveChildNodeAt(iIndex);
}

void TreeNode::RemoveAllChildNode()
{
	while (!m_aTreeNodes.empty()) {
		RemoveChildNodeAt(m_aTreeNodes.size() - 1);
	}
}

bool TreeNode::RemoveSelf()
{
	TreeView* tree = m_pTreeView;
	if (!tree || m_iDepth == ROOT_NODE_DEPTH) return false;
	for (auto it = m_aTreeNodes.rbegin(); it != m_aTreeNodes.rend(); ++it) {
		(*it)->RemoveSelf();
	}

	const int index = GetIndex();
	if (tree->IsAutoDestroy()) {
		m_aTreeNodes.clear();
	}
	else {
		m_pTreeView = nullptr;
		SetOwner(nullptr);
		SetIndex(-1);
		ListContainerElement::SetWindow(nullptr, nullptr, false);
	}
	return tree->ListBox::RemoveAt(index);
}

int TreeNode::GetDescendantNodeCount()
{
	int nodeCount = static_cast<int>(GetChildNodeCount());
	for (auto it = m_aTreeNodes.begin(); it != m_aTreeNodes.end(); ++it)
	{
		nodeCount += (*it)->GetDescendantNodeCount();
	}

	return nodeCount;
}

std::size_t TreeNode::GetChildNodeCount()
{
	return m_aTreeNodes.size();
}

TreeNode* TreeNode::GetChildNode(std::size_t iIndex)
{
	if (iIndex >= m_aTreeNodes.size()) return NULL;
	return m_aTreeNodes[iIndex];
}

int TreeNode::GetChildNodeIndex(TreeNode* pTreeNode)
{
	auto it = std::find(m_aTreeNodes.begin(), m_aTreeNodes.end(), pTreeNode);
	if (it == m_aTreeNodes.end()) {
		return -1;
	}
	return static_cast<int>(it - m_aTreeNodes.begin());
}

bool TreeNode::IsExpand() const
{
	return m_bExpand;
}

void TreeNode::SetExpand(bool bExpand)
{
	if (m_bExpand == bExpand) {
		return;
	}
	m_bExpand = bExpand;
	if (m_pTreeView) {
		m_pTreeView->Arrange();
		m_pTreeView->Invalidate();
	}
	Invalidate();
}

int TreeNode::GetDepth()
{
	return m_iDepth;
}

bool TreeNode::IsCheckable() const
{
	if (m_checkableOverride >= 0) return m_checkableOverride != 0;
	return m_pTreeView ? m_pTreeView->IsCheckable() : false;
}

void TreeNode::SetCheckable(bool bCheckable)
{
	m_checkableOverride = bCheckable ? 1 : 0;
	UpdateNodeLayoutPadding();
	Invalidate();
}

bool TreeNode::ShouldShowExpandIcon() const
{
	return m_pTreeView && m_pTreeView->IsShowExpandIcon();
}

void TreeNode::UpdateNodeLayoutPadding()
{
	if (!m_pTreeView || m_iDepth == ROOT_NODE_DEPTH) return;
	if (!m_bHasBasePadding) {
		m_iBaseLeftPadding = m_pLayout->GetPadding().left;
		m_bHasBasePadding = true;
	}
	UiRect padding = m_pLayout->GetPadding();
	padding.left = GetContentLeftOffset();
	m_pLayout->SetPadding(padding);
	for (TreeNode* child : m_aTreeNodes) {
		child->UpdateNodeLayoutPadding();
	}
}

UiRect TreeNode::GetExpandRect() const
{
	if (!ShouldShowExpandIcon() || m_iDepth < 0) return UiRect();
	const int indent = m_pTreeView ? TreeScale(m_pTreeView->GetIndent()) : 0;
	const int size = m_pTreeView ? TreeScale(m_pTreeView->GetExpandIconSize()) : TreeScale(16);
	const int left = m_rcItem.left + m_iBaseLeftPadding + m_iDepth * indent;
	const int top = m_rcItem.top + (m_rcItem.GetHeight() - size) / 2;
	return UiRect(left, top, left + size, top + size);
}

UiRect TreeNode::GetCheckBoxRect() const
{
	if (!IsCheckable() || m_iDepth < 0) return UiRect();
	const int indent = m_pTreeView ? TreeScale(m_pTreeView->GetIndent()) : 0;
	const int size = m_pTreeView ? TreeScale(m_pTreeView->GetCheckBoxSize()) : TreeScale(16);
	int left = m_rcItem.left + m_iBaseLeftPadding + m_iDepth * indent;
	if (ShouldShowExpandIcon()) {
		left += (m_pTreeView ? TreeScale(m_pTreeView->GetExpandIconSize()) : TreeScale(16)) + TreeScale(4);
	}
	const int top = m_rcItem.top + (m_rcItem.GetHeight() - size) / 2;
	return UiRect(left, top, left + size, top + size);
}

int TreeNode::GetContentLeftOffset() const
{
	if (!m_pTreeView || m_iDepth < 0) return m_iBaseLeftPadding;
	const int indent = TreeScale(m_pTreeView->GetIndent());
	int offset = m_iBaseLeftPadding + m_iDepth * indent;
	const bool showExpand = ShouldShowExpandIcon();
	const bool showCheck = IsCheckable();
	if (showExpand) {
		offset += TreeScale(m_pTreeView->GetExpandIconSize()) + TreeScale(4);
	}
	if (showCheck) {
		offset += TreeScale(m_pTreeView->GetCheckBoxSize()) + TreeScale(m_pTreeView->GetCheckBoxGap());
	}
	return offset;
}

void TreeNode::SetCheckStateInternal(TreeCheckState state)
{
	if (m_checkState != state) {
		m_checkState = state;
		Invalidate();
	}
}

void TreeNode::PropagateCheckStateDown(TreeCheckState state)
{
	for (TreeNode* child : m_aTreeNodes) {
		if (child->IsCheckable() && child->IsEnabled()) {
			child->SetCheckStateInternal(state);
			child->PropagateCheckStateDown(state);
		}
	}
}

bool TreeNode::HasExplicitCheckInSubtree() const
{
	for (TreeNode* child : m_aTreeNodes) {
		if (child->m_bExplicitCheckState || child->HasExplicitCheckInSubtree()) {
			return true;
		}
	}
	return false;
}

void TreeNode::SyncInitialCheckSubtree()
{
	if (m_aTreeNodes.empty()) return;

	if (m_bExplicitCheckState && m_checkState == TreeCheckState::Checked && !HasExplicitCheckInSubtree()) {
		PropagateCheckStateDown(TreeCheckState::Checked);
		return;
	}
	for (TreeNode* child : m_aTreeNodes) {
		child->SyncInitialCheckSubtree();
	}
	UpdateCheckStateFromChildren();
}

void TreeNode::UpdateCheckStateFromChildren()
{
	if (!IsCheckable()) return;
	int checkableCount = 0;
	int checkedCount = 0;
	int uncheckedCount = 0;
	for (TreeNode* child : m_aTreeNodes) {
		if (!child->IsCheckable()) continue;
		++checkableCount;
		if (child->m_checkState == TreeCheckState::Checked) ++checkedCount;
		else if (child->m_checkState == TreeCheckState::Unchecked) ++uncheckedCount;
	}
	if (checkableCount == 0) return;

	if (checkedCount == checkableCount) {
		SetCheckStateInternal(TreeCheckState::Checked);
	}
	else if (uncheckedCount == checkableCount) {
		SetCheckStateInternal(TreeCheckState::Unchecked);
	}
	else {
		SetCheckStateInternal(TreeCheckState::Indeterminate);
	}
}

void TreeNode::UpdateAncestorsCheckState()
{
	TreeNode* parent = m_pParentTreeNode;
	while (parent && parent->m_iDepth != ROOT_NODE_DEPTH) {
		parent->UpdateCheckStateFromChildren();
		parent = parent->m_pParentTreeNode;
	}
}

void TreeNode::NotifyCheckChanged()
{
	if (m_pWindow != NULL) {
		const WPARAM stateParam = static_cast<WPARAM>(m_checkState);
		const LPARAM nodeParam = reinterpret_cast<LPARAM>(this);
		m_pWindow->SendNotify(this, kEventValueChange, stateParam, nodeParam);
		if (m_pTreeView) {
			m_pWindow->SendNotify(m_pTreeView, kEventValueChange, stateParam, nodeParam);
		}
	}
}

void TreeNode::SetCheckState(TreeCheckState state, bool bNotify)
{
	m_bExplicitCheckState = true;
	const TreeCheckState previous = m_checkState;
	SetCheckStateInternal(state);

	const bool cascade = m_pTreeView ? m_pTreeView->IsCascadeCheck() : true;
	if (cascade && state != TreeCheckState::Indeterminate) {
		PropagateCheckStateDown(state);
	}
	if (cascade) {
		UpdateAncestorsCheckState();
	}
	if (m_pTreeView) {
		m_pTreeView->Invalidate();
	}
	if (bNotify && (m_checkState != previous || cascade)) {
		NotifyCheckChanged();
	}
}

void TreeNode::SetChecked(bool bChecked, bool bNotify)
{
	SetCheckState(bChecked ? TreeCheckState::Checked : TreeCheckState::Unchecked, bNotify);
}

void TreeNode::ToggleCheck(bool bNotify)
{
	if (!IsEnabled() || !IsCheckable()) return;
	const TreeCheckState next = (m_checkState == TreeCheckState::Checked)
		? TreeCheckState::Unchecked
		: TreeCheckState::Checked;
	SetCheckState(next, bNotify);
}

void TreeNode::HandleMessage(EventArgs& event)
{
	if (!IsEnabled()) {
		m_bCheckBoxHot = false;
		m_bExpandHot = false;
		m_pressedPart = kHitNone;
		ListContainerElement::HandleMessage(event);
		return;
	}

	CPoint pt = event.ptMouse;
	pt.Offset(GetScrollOffset());

	const bool hasExpand = ShouldShowExpandIcon() && !m_aTreeNodes.empty();
	const bool hasCheck = IsCheckable();
	const bool inExpand = hasExpand && GetExpandRect().IsPointIn(pt);
	const bool inCheck = hasCheck && GetCheckBoxRect().IsPointIn(pt);

	if (event.Type == kEventMouseMove) {
		if (m_bCheckBoxHot != inCheck || m_bExpandHot != inExpand) {
			m_bCheckBoxHot = inCheck;
			m_bExpandHot = inExpand;
			Invalidate();
		}
	}
	else if (event.Type == kEventMouseLeave) {
		if (m_bCheckBoxHot || m_bExpandHot) {
			m_bCheckBoxHot = false;
			m_bExpandHot = false;
			Invalidate();
		}
	}
	else if (event.Type == kEventSetCursor) {
		if (inCheck || inExpand) {
			::SetCursor(::LoadCursor(NULL, IDC_HAND));
			return;
		}
	}
	else if (event.Type == kEventMouseButtonDown) {
		if (inExpand) {
			m_pressedPart = kHitExpand;
			SetMouseFocused(true);
			Invalidate();
			return;
		}
		if (inCheck) {
			m_pressedPart = kHitCheckBox;
			SetMouseFocused(true);
			Invalidate();
			return;
		}
		m_pressedPart = kHitNone;
	}
	else if (event.Type == kEventMouseButtonUp) {
		if (m_pressedPart != kHitNone) {
			const HitPart part = m_pressedPart;
			m_pressedPart = kHitNone;
			SetMouseFocused(false);
			if (part == kHitExpand && inExpand) {
				SetExpand(!IsExpand());
			}
			else if (part == kHitCheckBox && inCheck) {
				ToggleCheck(true);
			}
			Invalidate();
			return;
		}
	}
	else if (event.Type == kEventInternalDoubleClick) {
		if (inExpand) {
			SetExpand(!IsExpand());
			return;
		}
		if (inCheck) {
			ToggleCheck(true);
			return;
		}
		if (m_pTreeView && !m_pTreeView->IsExpandOnClick() && !m_aTreeNodes.empty()) {
			SetExpand(!IsExpand());
		}
	}
	else if (event.Type == kEventInternalKillFocus) {
		m_pressedPart = kHitNone;
	}

	ListContainerElement::HandleMessage(event);
}

void TreeNode::PaintStatusImage(IRenderContext* pRender)
{
	ListContainerElement::PaintStatusImage(pRender);
	if (!pRender || !m_pTreeView || m_iDepth < 0) return;

	// 1. Expand / collapse indicator
	if (ShouldShowExpandIcon() && !m_aTreeNodes.empty()) {
		UiRect ex = GetExpandRect();
		if (!ex.IsRectEmpty()) {
			Image& img = m_bExpand ? m_pTreeView->m_expandExpandedImage : m_pTreeView->m_expandCollapsedImage;
			if (!img.imageAttribute.simageString.empty()) {
				DrawImage(pRender, img, MakeDestModify(m_rcItem, ex));
			}
			else {
				const DWORD color = m_pTreeView->ResolveColor(
					m_pTreeView->m_sExpandIconColor,
					IsEnabled() ? 0xff5a6d66 : 0xffa8b5b0);
				auto pen = GlobalManager::CreatePen(color, (std::max)(1, TreeScale(2)));
				pen->SetStartCap(IPen::LineCapRound);
				pen->SetEndCap(IPen::LineCapRound);
				pen->SetLineJoin(IPen::LineJoinRound);
				const int cx = ex.left + ex.GetWidth() / 2;
				const int cy = ex.top + ex.GetHeight() / 2;
				const int span = (std::max)(2, TreeScale(4));
				const int half = (std::max)(1, TreeScale(2));
				CPoint pts[3];
				if (m_bExpand) {
					pts[0] = CPoint(cx - span, cy - half);
					pts[1] = CPoint(cx, cy + half);
					pts[2] = CPoint(cx + span, cy - half);
				}
				else {
					pts[0] = CPoint(cx - half, cy - span);
					pts[1] = CPoint(cx + half, cy);
					pts[2] = CPoint(cx - half, cy + span);
				}
				auto path = GlobalManager::CreatePath();
				path->AddLines(pts, 3);
				pRender->DrawPath(path.get(), pen.get());
			}
		}
	}

	// 2. Tri-state checkbox
	if (IsCheckable()) {
		UiRect cb = GetCheckBoxRect();
		if (!cb.IsRectEmpty()) {
			Image* img = &m_pTreeView->m_uncheckedImage;
			if (m_checkState == TreeCheckState::Checked) img = &m_pTreeView->m_checkedImage;
			else if (m_checkState == TreeCheckState::Indeterminate) img = &m_pTreeView->m_indeterminateImage;

			if (!img->imageAttribute.simageString.empty()) {
				DrawImage(pRender, *img, MakeDestModify(m_rcItem, cb), IsEnabled() ? DUI_NOSET_VALUE : 110);
			}
			else {
				const int radius = TreeScale(m_pTreeView->GetCheckBoxRadius());
				const DWORD disabledColor = m_pTreeView->ResolveColor(m_pTreeView->m_sCheckBoxDisabledColor, 0xffc6d1cc);
				const DWORD checkedColor = m_pTreeView->ResolveColor(m_pTreeView->m_sCheckBoxCheckedColor, 0xff186653);
				const DWORD indetColor = m_pTreeView->m_sCheckBoxIndeterminateColor.empty()
					? checkedColor
					: m_pTreeView->ResolveColor(m_pTreeView->m_sCheckBoxIndeterminateColor, checkedColor);
				const DWORD markColor = m_pTreeView->ResolveColor(m_pTreeView->m_sCheckBoxMarkColor, 0xffffffff);

				auto boxPath = GlobalManager::CreatePath();
				AddRoundRect(boxPath.get(), cb, radius);

				if (m_checkState == TreeCheckState::Unchecked) {
					const DWORD fillColor = m_pTreeView->ResolveColor(m_pTreeView->m_sCheckBoxBkColor, 0xffffffff);
					const DWORD borderColor = !IsEnabled()
						? disabledColor
						: (m_bCheckBoxHot
							? m_pTreeView->ResolveColor(m_pTreeView->m_sCheckBoxHotBorderColor, checkedColor)
							: m_pTreeView->ResolveColor(m_pTreeView->m_sCheckBoxBorderColor, 0xff9fb0a9));
					auto fillBrush = GlobalManager::CreateBrush(fillColor);
					pRender->FillPath(boxPath.get(), fillBrush.get());
					auto borderPen = GlobalManager::CreatePen(borderColor, (std::max)(1, TreeScale(1)));
					pRender->DrawPath(boxPath.get(), borderPen.get());
				}
				else {
					const DWORD fillColor = !IsEnabled()
						? disabledColor
						: (m_checkState == TreeCheckState::Indeterminate ? indetColor : checkedColor);
					auto fillBrush = GlobalManager::CreateBrush(fillColor);
					pRender->FillPath(boxPath.get(), fillBrush.get());

					const int stroke = (std::max)(2, TreeScale(2));
					auto markPen = GlobalManager::CreatePen(markColor, stroke);
					markPen->SetStartCap(IPen::LineCapRound);
					markPen->SetEndCap(IPen::LineCapRound);
					markPen->SetLineJoin(IPen::LineJoinRound);

					const int w = cb.GetWidth();
					const int h = cb.GetHeight();
					if (m_checkState == TreeCheckState::Checked) {
						CPoint pts[3] = {
							CPoint(cb.left + w * 24 / 100, cb.top + h * 52 / 100),
							CPoint(cb.left + w * 43 / 100, cb.top + h * 71 / 100),
							CPoint(cb.left + w * 77 / 100, cb.top + h * 30 / 100)
						};
						auto markPath = GlobalManager::CreatePath();
						markPath->AddLines(pts, 3);
						pRender->DrawPath(markPath.get(), markPen.get());
					}
					else {
						const int cy = cb.top + h / 2;
						pRender->DrawLine(markPen.get(),
							cb.left + w * 25 / 100, cy,
							cb.right - w * 25 / 100, cy);
					}
				}
			}
		}
	}
}

void TreeNode::PaintText(IRenderContext* pRender)
{
	if (GetText().empty()) return;
	if (!m_pTreeView || (!ShouldShowExpandIcon() && !IsCheckable() && m_pTreeView->GetIndent() == 0)) {
		ListContainerElement::PaintText(pRender);
		return;
	}

	UiRect rc = m_rcItem;
	rc.left += GetContentLeftOffset() + m_rcTextPadding.left;
	rc.right -= m_rcTextPadding.right;
	rc.top += m_rcTextPadding.top;
	rc.bottom -= m_rcTextPadding.bottom;
	if (rc.GetWidth() <= 0 || rc.GetHeight() <= 0) return;

	std::wstring colorName;
	if (!IsEnabled()) {
		colorName = m_textColorMap[kControlStateDisabled];
	}
	else if (IsSelected() && !m_dwSelectedTextColor.empty()) {
		colorName = m_dwSelectedTextColor;
	}
	else {
		colorName = m_textColorMap[m_uButtonState];
		if (colorName.empty()) colorName = m_textColorMap[kControlStateNormal];
	}
	DWORD dwTextColor = GlobalManager::GetTextColor(colorName);
	pRender->DrawText(rc, GetText(), dwTextColor, m_sFontId, m_uTextStyle);
}

// ============================================================================
// TreeView
// ============================================================================

TreeView::TreeView() :
	ListBox(new VLayout),
	m_iIndent(0),
	m_bIndentSet(false),
	m_rootNode(),
	m_bCheckable(false),
	m_bCascadeCheck(true),
	m_bShowExpandIcon(false),
	m_expandOnClickOverride(-1),
	m_iCheckBoxSize(16),
	m_iCheckBoxGap(8),
	m_iCheckBoxRadius(4),
	m_iExpandIconSize(16)
{
	m_rootNode.reset(new TreeNode());
	m_rootNode->SetTreeView(this);
}

TreeView::~TreeView()
{
	if (!IsAutoDestroy()) m_rootNode->RemoveAllChildNode();
}

void TreeView::ClearImageCache()
{
	ListBox::ClearImageCache();
	m_uncheckedImage.ClearCache();
	m_checkedImage.ClearCache();
	m_indeterminateImage.ClearCache();
	m_expandCollapsedImage.ClearCache();
	m_expandExpandedImage.ClearCache();
}

void TreeView::SetIndent(int indent)
{
	m_iIndent = (std::max)(0, indent);
	m_bIndentSet = true;
	RefreshAllNodeLayout();
}

void TreeView::SetCheckable(bool bCheckable)
{
	if (m_bCheckable == bCheckable) return;
	m_bCheckable = bCheckable;
	if (bCheckable && !m_bIndentSet) {
		m_iIndent = 18;
	}
	RefreshAllNodeLayout();
}

void TreeView::SetCascadeCheck(bool bCascade)
{
	m_bCascadeCheck = bCascade;
}

void TreeView::SetShowExpandIcon(bool bShow)
{
	if (m_bShowExpandIcon == bShow) return;
	m_bShowExpandIcon = bShow;
	if (bShow && !m_bIndentSet) {
		m_iIndent = 18;
	}
	RefreshAllNodeLayout();
}

bool TreeView::IsExpandOnClick() const
{
	if (m_expandOnClickOverride >= 0) return m_expandOnClickOverride != 0;
	return !m_bCheckable && !m_bShowExpandIcon;
}

void TreeView::SetExpandOnClick(bool bExpandOnClick)
{
	m_expandOnClickOverride = bExpandOnClick ? 1 : 0;
}

void TreeView::RefreshAllNodeLayout()
{
	if (m_rootNode) {
		for (std::size_t i = 0; i < m_rootNode->GetChildNodeCount(); ++i) {
			m_rootNode->GetChildNode(i)->UpdateNodeLayoutPadding();
		}
	}
	Arrange();
	Invalidate();
}

DWORD TreeView::ResolveColor(const std::wstring& value, DWORD fallback) const
{
	if (value.empty()) return fallback;
	if (value.size() == 9 && value.front() == L'#') {
		return wcstoul(value.c_str() + 1, nullptr, 16);
	}
	if (value.size() == 7 && value.front() == L'#') {
		return 0xff000000 | wcstoul(value.c_str() + 1, nullptr, 16);
	}
	DWORD color = GlobalManager::GetTextColor(value);
	return color ? color : fallback;
}

void TreeView::CollectCheckedNodes(TreeNode* node, bool leavesOnly, std::vector<TreeNode*>& out) const
{
	if (!node) return;
	for (std::size_t i = 0; i < node->GetChildNodeCount(); ++i) {
		TreeNode* child = node->GetChildNode(i);
		if (child->IsChecked() && (!leavesOnly || child->GetChildNodeCount() == 0)) {
			out.push_back(child);
		}
		CollectCheckedNodes(child, leavesOnly, out);
	}
}

std::vector<TreeNode*> TreeView::GetCheckedNodes(bool leavesOnly) const
{
	std::vector<TreeNode*> out;
	CollectCheckedNodes(m_rootNode.get(), leavesOnly, out);
	return out;
}

void TreeView::SetAllChecked(bool bChecked, bool bNotify)
{
	if (!m_rootNode) return;
	const TreeCheckState state = bChecked ? TreeCheckState::Checked : TreeCheckState::Unchecked;
	for (std::size_t i = 0; i < m_rootNode->GetChildNodeCount(); ++i) {
		TreeNode* child = m_rootNode->GetChildNode(i);
		if (child->IsCheckable() && child->IsEnabled()) {
			child->SetCheckStateInternal(state);
			child->PropagateCheckStateDown(state);
		}
	}
	Invalidate();
	if (bNotify && m_pWindow != NULL) {
		m_pWindow->SendNotify(this, kEventValueChange, static_cast<WPARAM>(state), 0);
	}
}

void TreeView::ExpandSubtree(TreeNode* node, bool bExpand)
{
	if (!node) return;
	for (std::size_t i = 0; i < node->GetChildNodeCount(); ++i) {
		TreeNode* child = node->GetChildNode(i);
		if (child->GetChildNodeCount() > 0) {
			child->m_bExpand = bExpand;
			ExpandSubtree(child, bExpand);
		}
	}
}

void TreeView::ExpandAll(bool bExpand)
{
	ExpandSubtree(m_rootNode.get(), bExpand);
	Arrange();
	Invalidate();
}

void TreeView::SetAttribute(const std::wstring& strName, const std::wstring& strValue)
{
	if (strName == _T("indent")) {
		SetIndent(_ttoi(strValue.c_str()));
	}
	else if (strName == _T("checkable")) {
		SetCheckable(strValue == _T("true"));
	}
	else if (strName == _T("cascadecheck")) {
		SetCascadeCheck(strValue == _T("true"));
	}
	else if (strName == _T("showexpandicon")) {
		SetShowExpandIcon(strValue == _T("true"));
	}
	else if (strName == _T("expandonclick")) {
		SetExpandOnClick(strValue == _T("true"));
	}
	else if (strName == _T("checkboxsize")) {
		m_iCheckBoxSize = (std::max)(8, _ttoi(strValue.c_str()));
		RefreshAllNodeLayout();
	}
	else if (strName == _T("checkboxgap")) {
		m_iCheckBoxGap = (std::max)(0, _ttoi(strValue.c_str()));
		RefreshAllNodeLayout();
	}
	else if (strName == _T("checkboxradius")) {
		m_iCheckBoxRadius = (std::max)(0, _ttoi(strValue.c_str()));
		Invalidate();
	}
	else if (strName == _T("expandiconsize")) {
		m_iExpandIconSize = (std::max)(8, _ttoi(strValue.c_str()));
		RefreshAllNodeLayout();
	}
	else if (strName == _T("nodeclass")) {
		m_sNodeClass = strValue;
	}
	else if (strName == _T("checkboxbordercolor")) {
		m_sCheckBoxBorderColor = strValue;
		Invalidate();
	}
	else if (strName == _T("checkboxbkcolor")) {
		m_sCheckBoxBkColor = strValue;
		Invalidate();
	}
	else if (strName == _T("checkboxcheckedcolor")) {
		m_sCheckBoxCheckedColor = strValue;
		Invalidate();
	}
	else if (strName == _T("checkboxindeterminatecolor")) {
		m_sCheckBoxIndeterminateColor = strValue;
		Invalidate();
	}
	else if (strName == _T("checkboxmarkcolor")) {
		m_sCheckBoxMarkColor = strValue;
		Invalidate();
	}
	else if (strName == _T("checkboxhotbordercolor")) {
		m_sCheckBoxHotBorderColor = strValue;
		Invalidate();
	}
	else if (strName == _T("checkboxdisabledcolor")) {
		m_sCheckBoxDisabledColor = strValue;
		Invalidate();
	}
	else if (strName == _T("expandiconcolor")) {
		m_sExpandIconColor = strValue;
		Invalidate();
	}
	else if (strName == _T("uncheckedimage")) {
		m_uncheckedImage.SetImageString(strValue);
		Invalidate();
	}
	else if (strName == _T("checkedimage")) {
		m_checkedImage.SetImageString(strValue);
		Invalidate();
	}
	else if (strName == _T("indeterminateimage")) {
		m_indeterminateImage.SetImageString(strValue);
		Invalidate();
	}
	else if (strName == _T("expandcollapsedimage")) {
		m_expandCollapsedImage.SetImageString(strValue);
		Invalidate();
	}
	else if (strName == _T("expandexpandedimage")) {
		m_expandExpandedImage.SetImageString(strValue);
		Invalidate();
	}
	else {
		ListBox::SetAttribute(strName, strValue);
	}
}

void TreeView::HandleMessage(EventArgs& event)
{
	if (event.Type == kEventKeyDown && IsEnabled()) {
		const int cur = GetCurSel();
		TreeNode* current = (cur >= 0 && cur < GetCount()) ? dynamic_cast<TreeNode*>(GetItemAt(cur)) : nullptr;
		if (current) {
			if (event.chKey == VK_SPACE && current->IsCheckable()) {
				current->ToggleCheck(true);
				return;
			}
			if (event.chKey == VK_RIGHT && current->GetChildNodeCount() > 0) {
				if (!current->IsExpand()) {
					current->SetExpand(true);
				}
				else {
					TreeNode* firstChild = current->GetChildNode(0);
					if (firstChild) SelectItem(firstChild->GetIndex(), false, true);
				}
				return;
			}
			if (event.chKey == VK_LEFT) {
				if (current->GetChildNodeCount() > 0 && current->IsExpand()) {
					current->SetExpand(false);
				}
				else if (current->GetParentNode() && current->GetParentNode()->GetDepth() != ROOT_NODE_DEPTH) {
					SelectItem(current->GetParentNode()->GetIndex(), false, true);
				}
				return;
			}
		}
	}
	ListBox::HandleMessage(event);
}

bool TreeView::Add(Control* pControl)
{
	if (auto* node = dynamic_cast<TreeNode*>(pControl)) {
		return m_rootNode->AddChildNode(node);
	}
	ASSERT(FALSE);
	return false;
}

bool TreeView::AddAt(Control* pControl, std::size_t iIndex)
{
	if (auto* node = dynamic_cast<TreeNode*>(pControl)) {
		return m_rootNode->AddChildNodeAt(node, iIndex);
	}
	ASSERT(FALSE);
	return false;
}

bool TreeView::Remove(Control* pControl)
{
	if (auto* node = dynamic_cast<TreeNode*>(pControl)) {
		if (node->GetParentNode()) {
			return node->GetParentNode()->RemoveChildNode(node);
		}
	}
	ASSERT(FALSE);
	return false;
}

bool TreeView::RemoveAt(std::size_t iIndex)
{
	ASSERT(FALSE);
	return false;
}

void TreeView::RemoveAll()
{
	m_rootNode->RemoveAllChildNode();
}

void TreeView::SetWindow(Window* pManager, Box* pParent, bool bInit)
{
	ListBox::SetWindow(pManager, pParent, bInit);
	if (NULL != pParent) m_rootNode->SetWindow(pManager, pParent, bInit);
}

}
