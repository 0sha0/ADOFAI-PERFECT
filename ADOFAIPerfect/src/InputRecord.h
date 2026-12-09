#pragma once
// ============================================================
// InputRecord.h — 键盘输入记录 / 记录谱面回放
//   · 记录模式：记录自定义物理键的按下时刻、判定偏差和键位；
//   · 记录打模式：自动读取 .adfr 并绘制独立下落 Overlay（默认 10K）。
// 两个 PAGE 共用同一格式，不修改游戏谱面、输入或成绩。
// ============================================================
namespace InputRecord
{
    constexpr int kMaxKeys = 10;

    void TickAndDrawOverlay();       // 渲染线程，每帧
    void Shutdown();

    bool RecordingEnabled();
    void SetRecordingEnabled(bool on);
    bool RecordingActive();
    int  RecordedEventCount();
    const char* RecordStatus();
    const char* LastSavedFile();

    bool ReplayEnabled();
    void SetReplayEnabled(bool on);
    bool ReplayLoaded();
    int  ReplayEventCount();
    void ReplayStats(float* averageMs, int* earlyPercent, int* latePercent);
    const char* ReplayStatus();
    const char* ReplayPath();
    void SetReplayPath(const char* path);
    void ReloadReplay();

    int  RecordKeyGet(int slot);
    void RecordKeySet(int slot, int vk);
    int  ReplayLaneCount();
    void ReplayLaneCountSet(int count);
    int  ReplayKeyGet(int slot);
    void ReplayKeySet(int slot, int vk);
    int  ReplayLeadMs();
    void ReplayLeadMsSet(int ms);

    void DrawRecordKeyBinder(const char* id);
    void DrawReplayKeyBinder(const char* id);
}
