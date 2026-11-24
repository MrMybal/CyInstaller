#pragma once

// Includes CyUI after <windows.h>: Windows defines `pascal` (a calling convention), which is
// also a language name in CyUI's code module. Always include CyUI through this header.

#ifdef _WIN32
#include <windows.h>
#ifdef pascal
#undef pascal
#endif
#endif

#include <cyui/CyUI.h>
#include <cyui/modules/DocumentViews.h>
#include <imgui.h>
