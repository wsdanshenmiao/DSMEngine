#pragma once
#ifndef __WINDOWUI_H__
#define __WINDOWUI_H__


#include "Runtime/Core/Event/Event.h"

namespace DSM {
    struct WindowUI
    {
        virtual ~WindowUI() = default;
        virtual void OnGUI() = 0;
        virtual void OnEvent(Event& event) = 0;
    };
} // namespace DSM

#endif