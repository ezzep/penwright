// SPDX-License-Identifier: GPL-3.0-or-later
#include "lokkeys.h"

namespace LokKeys
{
// Values from the public com.sun.star.awt.Key constants group.
enum AwtKey {
    NUM0 = 256,
    A = 512,
    F1 = 768,
    DOWN = 1024,
    UP = 1025,
    LEFT = 1026,
    RIGHT = 1027,
    HOME = 1028,
    END = 1029,
    PAGEUP = 1030,
    PAGEDOWN = 1031,
    RETURN = 1280,
    ESCAPE = 1281,
    TAB = 1282,
    BACKSPACE = 1283,
    SPACE = 1284,
    INSERT = 1285,
    DELETE = 1286,
};

int keyCode(int qtKey)
{
    if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9)
        return NUM0 + (qtKey - Qt::Key_0);
    if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z)
        return A + (qtKey - Qt::Key_A);
    if (qtKey >= Qt::Key_F1 && qtKey <= Qt::Key_F26)
        return F1 + (qtKey - Qt::Key_F1);

    switch (qtKey) {
    case Qt::Key_Down: return DOWN;
    case Qt::Key_Up: return UP;
    case Qt::Key_Left: return LEFT;
    case Qt::Key_Right: return RIGHT;
    case Qt::Key_Home: return HOME;
    case Qt::Key_End: return END;
    case Qt::Key_PageUp: return PAGEUP;
    case Qt::Key_PageDown: return PAGEDOWN;
    case Qt::Key_Return:
    case Qt::Key_Enter: return RETURN;
    case Qt::Key_Escape: return ESCAPE;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return TAB;
    case Qt::Key_Backspace: return BACKSPACE;
    case Qt::Key_Space: return SPACE;
    case Qt::Key_Insert: return INSERT;
    case Qt::Key_Delete: return DELETE;
    default: return 0;
    }
}

int modifiers(Qt::KeyboardModifiers mods)
{
    int result = 0;
    if (mods & Qt::ShiftModifier)
        result |= Shift;
    if (mods & Qt::ControlModifier)
        result |= Mod1;
    if (mods & Qt::AltModifier)
        result |= Mod2;
    return result;
}

int mouseButtons(Qt::MouseButtons buttons)
{
    int result = 0;
    if (buttons & Qt::LeftButton)
        result |= 1;
    if (buttons & Qt::MiddleButton)
        result |= 2;
    if (buttons & Qt::RightButton)
        result |= 4;
    return result;
}
}
