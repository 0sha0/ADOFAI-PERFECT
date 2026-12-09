#pragma once
#include <vector>

namespace MuseInput
{
    struct Press { bool ground = false, air = false; };
    std::vector<int> Keys(int lane);
    void SetKeys(int lane, const std::vector<int>& keys);
    void OnKey(int key, bool down);
    void Reset();
    void Sample(bool allowed);
    std::vector<Press> Poll(bool allowed);
    void DrawSettings();
}
