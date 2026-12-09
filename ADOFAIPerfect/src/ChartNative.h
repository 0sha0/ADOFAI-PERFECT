#pragma once
#include "ChartCore.h"
#include "CheatState.h"

namespace Chart4K
{
    struct NativeScene
    {
        ImDrawList* draw = nullptr;
        CheatState::Status status;
        float width = 0.f, height = 0.f, unit = 1.f, scale = 1.f;
        float left = 0.f, right = 0.f, top = 0.f, bottom = 0.f, contentTop = 0.f;
        double clock = 0.0, preempt = 2.0;
    };
    struct NativeFeedback
    {
        double age = 10.0;
        ImU32 color = 0;
        int kind = -1;
    };
    bool BeginNativeScene(int mode, double clock, NativeScene& scene);
    void EndNativeScene(const NativeScene& scene, const char* hint);
    NativeFeedback NativeHitFeedback(int mode, const CheatState::Status& status);
    void DrawNativeFeedback(const NativeScene& scene, const NativeFeedback& feedback, ImVec2 position, float radius);
    const char* NativeHoldLabel();
    void DrawNativeTapCount(ImDrawList* draw, ImVec2 position, int taps, float unit);
}
