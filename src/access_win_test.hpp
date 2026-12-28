#pragma once
#include "access.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <uiautomation.h>

namespace tessel::detail {
// Use the actual in-process provider without a renderer or a desktop UIA client.
// The caller owns a reference to the root, independent of the window lifetime.
std::unique_ptr<Accessibility> testAutomation(Column&, HWND, IRawElementProviderFragment**);
}
