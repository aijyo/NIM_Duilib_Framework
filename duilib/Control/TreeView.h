#ifndef UI_CONTROL_TREEVIEW_H_
#define UI_CONTROL_TREEVIEW_H_

#pragma once

namespace ui
{

#define ROOT_NODE_DEPTH  -1

enum class TreeCheckState
{
	Unchecked = 0,
	Checked = 1,
	Indeterminate = 2
};

class TreeView;
class UILIB_API TreeNode : public ListContainerElement
{
	friend class TreeView;
public:
	TreeNode();
	~TreeNode() override;
	TreeNode(const TreeNode& r) = delete;
	TreeNode& operator=(const TreeNode& r) = delete;

	virtual bool IsVisible() const override;
	virtual void SetInternVisible(bool bVisible) override;
	virtual void SetWindow(Window* pManager, Box* pParent, bool bInit = true) override;
	virtual bool Add(Control* pControl) override;
	virtual void SetAttribute(const std::wstring& strName, const std::wstring& strValue) override;
	virtual void HandleMessage(EventArgs& event) override;
	virtual void PaintStatusImage(IRenderContext* pRender) override;
	virtual void PaintText(IRenderContext* pRender) override;

	virtual bool OnClickItem(EventArgs* param);

	void SetTreeView(TreeView* pTreeView);
	TreeView* GetTreeView() const { return m_pTreeView; }

	TreeNode* GetParentNode();
	void SetParentNode(TreeNode* pParentTreeNode);

	bool AddChildNode(TreeNode* pTreeNode);
	bool AddChildNodeAt(TreeNode* pTreeNode, std::size_t iIndex);
	bool RemoveChildNodeAt(std::size_t index);
	bool RemoveChildNode(TreeNode* pTreeNode);
	void RemoveAllChildNode();

	int GetDescendantNodeCount();
	std::size_t GetChildNodeCount();
	TreeNode* GetChildNode(std::size_t iIndex);
	int	GetChildNodeIndex(TreeNode* pTreeNode);

	bool IsExpand() const;
	void SetExpand(bool bExpand);

	int GetDepth();

	// Tri-state check support
	TreeCheckState GetCheckState() const { return m_checkState; }
	void SetCheckState(TreeCheckState state, bool bNotify = true);
	bool IsChecked() const { return m_checkState == TreeCheckState::Checked; }
	bool IsIndeterminate() const { return m_checkState == TreeCheckState::Indeterminate; }
	void SetChecked(bool bChecked, bool bNotify = true);
	void ToggleCheck(bool bNotify = true);

	bool IsCheckable() const;
	void SetCheckable(bool bCheckable);

	UiRect GetExpandRect() const;
	UiRect GetCheckBoxRect() const;

	void AttachCheckChange(const EventCallback& callback) { OnEvent[kEventValueChange] += callback; }

private:
	enum HitPart
	{
		kHitNone = 0,
		kHitExpand = 1,
		kHitCheckBox = 2
	};

	bool RemoveSelf();
	int AttachSubtreeToTreeView(TreeView* pTreeView, int depth, int insertIndex);
	void UpdateNodeLayoutPadding();
	int GetContentLeftOffset() const;
	void SetCheckStateInternal(TreeCheckState state);
	void PropagateCheckStateDown(TreeCheckState state);
	void SyncInitialCheckSubtree();
	bool HasExplicitCheckInSubtree() const;
	void UpdateCheckStateFromChildren();
	void UpdateAncestorsCheckState();
	void NotifyCheckChanged();
	bool ShouldShowExpandIcon() const;

private:
	int m_iDepth;
	bool m_bExpand;
	TreeView *m_pTreeView;
	TreeNode *m_pParentTreeNode;
	std::vector<TreeNode*> m_aTreeNodes;

	TreeCheckState m_checkState;
	int m_checkableOverride; // -1 inherit from TreeView, 0 false, 1 true
	bool m_bExplicitCheckState;
	bool m_bHasCustomClass;
	bool m_bClickBound;
	bool m_bCheckBoxHot;
	bool m_bExpandHot;
	HitPart m_pressedPart;
	int m_iBaseLeftPadding;
	bool m_bHasBasePadding;
};

class UILIB_API TreeView : public ListBox
{
	friend class TreeNode;
public:
	TreeView(void);
	~TreeView() override;
	void ClearImageCache() override;

	virtual void SetAttribute(const std::wstring& strName, const std::wstring& strValue) override;
	virtual void HandleMessage(EventArgs& event) override;

	TreeNode* GetRootNode()	{ return m_rootNode.get(); }

	int GetIndent() const { return m_iIndent; }
	void SetIndent(int indent);

	// Checkable & cascade options
	bool IsCheckable() const { return m_bCheckable; }
	void SetCheckable(bool bCheckable);

	bool IsCascadeCheck() const { return m_bCascadeCheck; }
	void SetCascadeCheck(bool bCascade);

	bool IsShowExpandIcon() const { return m_bShowExpandIcon || m_bCheckable; }
	void SetShowExpandIcon(bool bShow);

	bool IsExpandOnClick() const;
	void SetExpandOnClick(bool bExpandOnClick);

	std::vector<TreeNode*> GetCheckedNodes(bool leavesOnly = false) const;
	void SetAllChecked(bool bChecked, bool bNotify = true);
	void ExpandAll(bool bExpand = true);

	void AttachCheckChange(const EventCallback& callback) { OnEvent[kEventValueChange] += callback; }

	// Style accessors (all configurable via XML)
	int GetCheckBoxSize() const { return m_iCheckBoxSize; }
	int GetCheckBoxGap() const { return m_iCheckBoxGap; }
	int GetCheckBoxRadius() const { return m_iCheckBoxRadius; }
	int GetExpandIconSize() const { return m_iExpandIconSize; }
	const std::wstring& GetNodeClass() const { return m_sNodeClass; }

private:
	bool Add(Control* pControl) override;
	bool AddAt(Control* pControl, std::size_t iIndex) override;
	bool Remove(Control* pControl) override;
	bool RemoveAt(std::size_t iIndex) override;
	void RemoveAll() override;

	virtual void SetWindow(Window* pManager, Box* pParent, bool bInit = true) override;

	void RefreshAllNodeLayout();
	DWORD ResolveColor(const std::wstring& value, DWORD fallback) const;
	void CollectCheckedNodes(TreeNode* node, bool leavesOnly, std::vector<TreeNode*>& out) const;
	void ExpandSubtree(TreeNode* node, bool bExpand);

private:
	int m_iIndent;
	bool m_bIndentSet;
	std::unique_ptr<TreeNode> m_rootNode;

	bool m_bCheckable;
	bool m_bCascadeCheck;
	bool m_bShowExpandIcon;
	int m_expandOnClickOverride; // -1 auto, 0 false, 1 true

	int m_iCheckBoxSize;
	int m_iCheckBoxGap;
	int m_iCheckBoxRadius;
	int m_iExpandIconSize;

	std::wstring m_sNodeClass;
	std::wstring m_sCheckBoxBorderColor;
	std::wstring m_sCheckBoxBkColor;
	std::wstring m_sCheckBoxCheckedColor;
	std::wstring m_sCheckBoxIndeterminateColor;
	std::wstring m_sCheckBoxMarkColor;
	std::wstring m_sCheckBoxHotBorderColor;
	std::wstring m_sCheckBoxDisabledColor;
	std::wstring m_sExpandIconColor;

	Image m_uncheckedImage;
	Image m_checkedImage;
	Image m_indeterminateImage;
	Image m_expandCollapsedImage;
	Image m_expandExpandedImage;
};

}

#endif // UI_CONTROL_TREEVIEW_H_
