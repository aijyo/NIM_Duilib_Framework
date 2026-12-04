#include "stdafx.h"
#include "advanced_controls.h"

ui::Control* nim_comp::CreateAdvancedControl(const std::wstring& name)
{
    if (name == L"DateTimePicker") return new ui::DateTimePicker;
    if (name == L"ColorPicker") return new ui::ColorPicker;
    if (name == L"DialogService") return new ui::DialogService;
    if (name == L"Tag") return new ui::Tag;
    if (name == L"HotKeyBox") return new ui::HotKeyBox;
    if (name == L"PasswordBox") return new ui::PasswordBox;
    if (name == L"RangeSlider") return new ui::RangeSlider;
    if (name == L"StockChart") return new ui::StockChart;
    if (name == L"BusyIndicator") return new ui::BusyIndicator;
    if (name == L"Drawer") return new ui::Drawer;
    if (name == L"NotificationHost") return new ui::NotificationHost;
    if (name == L"DataGrid") return new ui::DataGrid;
    if (name == L"SplitView") return new ui::SplitView;
    if (name == L"SearchComboBox") return new ui::SearchComboBox;
    if (name == L"SpinBox") return new ui::SpinBox;
    if (name == L"MultiSelectComboBox") return new ui::MultiSelectComboBox;
    if (name == L"DateRangePicker") return new ui::DateRangePicker;
    if (name == L"PropertyGrid") return new ui::PropertyGrid;
    if (name == L"PropertyItem") return new ui::PropertyItem;
    if (name == L"SearchBox") return new ui::SearchBox;
    if (name == L"Flyout") return new ui::Flyout;
    if (name == L"Expander") return new ui::Expander;
    if (name == L"MotionBox") return new ui::MotionBox;
    if (name == L"ToggleSwitch") return new ui::ToggleSwitch;
    if (name == L"BreadcrumbBar") return new ui::BreadcrumbBar;
    if (name == L"NavigationView") return new ui::NavigationView;
    if (name == L"NavigationPage") return new ui::NavigationPage;
    if (name == L"ContentDialogHost") return new ui::ContentDialogHost;
    if (name == L"Badge") return new ui::Badge;
    if (name == L"FontIcon") return new ui::FontIcon;
    if (name == L"TimePicker") return new ui::TimePicker;
    if (name == L"AutoSuggestBox") return new ui::AutoSuggestBox;
    if (name == L"VirtualizingGridView") return new ui::VirtualizingGridView;
    if (name == L"Pager") return new ui::Pager;
    if (name == L"SplitButton") return new ui::SplitButton;
    if (name == L"Wizard") return new ui::Wizard;
    if (name == L"WizardPage") return new ui::WizardPage;
    if (name == L"DatePicker") return new ui::DatePicker;
    if (name == L"Calendar") return new ui::Calendar;
    if (name == L"TabView") return new ui::TabView;
    if (name == L"TabPage") return new ui::TabPage;
    if (name == L"FormGrid") return new ui::FormGrid;
    if (name == L"GridCell") return new ui::GridCell;
    if (name == L"ValidationField") return new ui::ValidationField;
    if (name == L"PathPicker") return new ui::PathPicker;
    if (name == L"EmptyState") return new ui::EmptyState;
    if (name == L"InfoBar") return new ui::InfoBar;
    if (name == L"CommandBar") return new ui::CommandBar;
    if (name == L"WrapPanel") return new ui::WrapPanel;
    if (name == L"DockPanel") return new ui::DockPanel;
    if (name == L"DockPane") return new ui::DockPane;
    if (name == L"UniformGrid") return new ui::UniformGrid;
    if (name == L"RichToolTip") return new ui::RichToolTip;
    if (name == L"FileDropZone") return new ui::FileDropZone;
    if (name == L"SchemaForm") return new ui::SchemaForm;
    if (name == L"SchemaField") return new ui::SchemaField;
    if (name == L"CollectionEditor") return new ui::CollectionEditor;
    if (name == L"RichTextBlock") return new ui::RichTextBlock;
    if (name == L"RichTextRun") return new ui::RichTextRun;
    if (name == L"EnsembleScore") return new ui::EnsembleScore;
    if (name == L"TreeGrid") return new ui::TreeGrid;
    if (name == L"LogView") return new ui::LogView;
    return nullptr;
}
