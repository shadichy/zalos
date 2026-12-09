#pragma once
#ifdef ZALOS_PLATFORM_ANDROID
#include "android/system_tray_android.h"
#else
#include "system_tray_desktop.h"
#endif
