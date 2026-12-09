#pragma once
#include "imgui.h"

namespace MuseSkin
{
    bool Ready();
    const char* StatusText();
    float Duration(const char* model, const char* animation);
    bool Draw(ImDrawList* draw, const char* model, const char* animation, double seconds,
        ImVec2 origin, float scale, bool loop = false, float alpha = 1.f,
        const char* previous = nullptr, double previousSeconds = 0.0, float blend = 1.f);
}
