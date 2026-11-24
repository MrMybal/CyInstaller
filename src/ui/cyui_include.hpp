#pragma once

// Includes CyUI after <windows.h>: Windows defines `pascal` (a calling convention), which is
// also a language name in CyUI's code module. Always include CyUI through this header.

#include <windows.h>

#ifdef pascal
#undef pascal
#endif

#include <cyui/CyUI.h>
#include <cyui/modules/DocumentViews.h>
#include <imgui.h>
