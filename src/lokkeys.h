// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <Qt>

/// Maps Qt keys to the key codes LibreOfficeKit expects (com.sun.star.awt.Key values).
namespace LokKeys
{
enum Modifier {
    Shift = 0x1000,
    Mod1 = 0x2000, // Ctrl
    Mod2 = 0x4000, // Alt
};

/// Key code for @p qtKey, or 0 when the key has no LibreOffice equivalent.
int keyCode(int qtKey);
/// LibreOffice modifier bits for Qt keyboard modifiers.
int modifiers(Qt::KeyboardModifiers mods);
/// LibreOffice mouse button bits (1 left, 2 middle, 4 right).
int mouseButtons(Qt::MouseButtons buttons);
}
