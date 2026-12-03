#pragma once

ui::WindowImplBase* CreateSettingsGallery();
#ifdef NIM_CONTROLS_WITH_WEBVIEW2
ui::WindowImplBase* CreateWebGallery();
#endif
