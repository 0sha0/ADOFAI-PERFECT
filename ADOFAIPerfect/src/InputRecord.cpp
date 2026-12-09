#include "InputRecord.h"
#include "Chart4K.h"
#include "ChartCore.h"
#include "CheatState.h"
#include "Lang.h"
#include "Log.h"
#include "UiKit.h"

#include <windows.h>
#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace InputRecord
{
    namespace
    {
        constexpr const char* kFileMagic = "ADOFAI-PERFECT-INPUT";
        constexpr int kFileVersion = 1;
        constexpr int kMaxReplayKeys = 16;
        constexpr DWORD kSongEndHoldMs = 700;

        struct Event
        {
            double actual = 0.0;
            double offsetMs = 0.0;
            int vk = 0;
            int lane = -1;
            char key[24] = {};
        };

        static std::atomic<bool> g_recordOn{ false };
        static std::atomic<bool> g_replayOn{ false };
        static std::atomic<int>  g_replayLanes{ 10 };
        static std::atomic<int>  g_replayLeadMs{ 2600 };
        static std::atomic<int>  g_recordKeys[kMaxKeys] = {};
        static std::atomic<int>  g_replayKeys[kMaxReplayKeys] = {};
        static std::atomic<bool> g_cfgLoaded{ false };

        static bool g_recordActive = false;
        static bool g_wasPlaying = false;
        static bool g_waitLeavePlay = false;
        static double g_lastClock = -1e9;
        static DWORD g_leftPlayTick = 0;
        static bool g_keyWas[kMaxKeys] = {};
        static std::vector<Event> g_recordEvents;
        static std::vector<Event> g_replayEvents;
        static std::string g_lastFile;
        static std::string g_replayPath;
        static std::string g_recordStatus;
        static std::string g_replayStatus;
        static uint64_t g_replayFileStamp = 0;
        static int g_keyCapRecord = -1;
        static int g_keyCapReplay = -1;

        static const int kDefaultRecordKeys[kMaxKeys] = {
            'S', 'D', 'F', 'J', 'K', 'L', 'A', 0xBA, 'G', 'H'
        };
        static const int kDefaultReplayKeys[kMaxReplayKeys] = {
            'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', 0xBA,
            'Q', 'W', 'E', 'R', 'T', 'Y'
        };

        static void EnsureDirectory(const std::string& path)
        {
            std::string cur;
            for (char c : path)
            {
                cur.push_back(c);
                if ((c == '\\' || c == '/') && cur.size() > 3)
                    CreateDirectoryA(cur.c_str(), nullptr);
            }
            if (!path.empty())
                CreateDirectoryA(path.c_str(), nullptr);
        }

        static std::string DefaultRecordDir()
        {
            std::string dir = I18N::Prefs::Dir();
            if (dir.empty())
            {
                char tmp[MAX_PATH] = {};
                if (GetEnvironmentVariableA("LOCALAPPDATA", tmp, MAX_PATH))
                    dir = tmp;
            }
            while (!dir.empty() && (dir.back() == '\\' || dir.back() == '/'))
                dir.pop_back();
            return dir + "\\records\\input";
        }

        static bool KeyCapturable(int vk)
        {
            if (vk <= 0) return false;
            if (vk >= VK_LBUTTON && vk <= VK_XBUTTON2) return false;
            if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU ||
                vk == VK_LSHIFT || vk == VK_RSHIFT ||
                vk == VK_LCONTROL || vk == VK_RCONTROL ||
                vk == VK_LMENU || vk == VK_RMENU)
                return false;
            return true;
        }

        static void KeyName(int vk, char* out, size_t n)
        {
            if (!out || n == 0) return;
            out[0] = 0;
            switch (vk)
            {
            case VK_SPACE:     snprintf(out, n, "Space"); return;
            case VK_RETURN:    snprintf(out, n, "Enter"); return;
            case VK_TAB:       snprintf(out, n, "Tab"); return;
            case VK_LEFT:      snprintf(out, n, "Left"); return;
            case VK_UP:        snprintf(out, n, "Up"); return;
            case VK_RIGHT:     snprintf(out, n, "Right"); return;
            case VK_DOWN:      snprintf(out, n, "Down"); return;
            case VK_OEM_1:     snprintf(out, n, ";"); return;
            case VK_OEM_PLUS:  snprintf(out, n, "="); return;
            case VK_OEM_COMMA: snprintf(out, n, ","); return;
            case VK_OEM_MINUS: snprintf(out, n, "-"); return;
            case VK_OEM_PERIOD:snprintf(out, n, "."); return;
            case VK_OEM_2:     snprintf(out, n, "/"); return;
            case VK_OEM_3:     snprintf(out, n, "`"); return;
            case VK_OEM_4:     snprintf(out, n, "["); return;
            case VK_OEM_5:     snprintf(out, n, "\\"); return;
            case VK_OEM_6:     snprintf(out, n, "]"); return;
            case VK_OEM_7:     snprintf(out, n, "'"); return;
            default: break;
            }
            if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z'))
            {
                out[0] = (char)vk;
                out[1] = 0;
                return;
            }
            if (vk >= VK_F1 && vk <= VK_F24)
            {
                snprintf(out, n, "F%d", vk - VK_F1 + 1);
                return;
            }
            snprintf(out, n, "VK%02X", vk);
        }

        static void LoadConfigOnce()
        {
            if (g_cfgLoaded.exchange(true, std::memory_order_relaxed))
                return;
            for (int i = 0; i < kMaxKeys; i++)
            {
                char key[32];
                snprintf(key, sizeof(key), "inputrec.key%d", i);
                g_recordKeys[i].store(I18N::Prefs::GetInt(key, kDefaultRecordKeys[i]),
                                      std::memory_order_relaxed);
            }
            for (int i = 0; i < kMaxReplayKeys; i++)
            {
                char key[32];
                snprintf(key, sizeof(key), "replay.key%d", i);
                g_replayKeys[i].store(I18N::Prefs::GetInt(key, kDefaultReplayKeys[i]),
                                      std::memory_order_relaxed);
            }
            g_replayLanes.store(std::clamp(I18N::Prefs::GetInt("replay.lanes", 10), 4, kMaxReplayKeys));
            g_replayLeadMs.store(std::clamp(I18N::Prefs::GetInt("replay.lead_ms", 2600), 800, 6000));
            g_recordOn.store(I18N::Prefs::GetInt("inputrec.on", 0) != 0);
            g_replayOn.store(I18N::Prefs::GetInt("replay.on", 0) != 0);
            char path[MAX_PATH * 2] = {};
            I18N::Prefs::GetStr("replay.path", path, sizeof(path), "");
            if (path[0])
                g_replayPath = path;
            g_recordStatus = "Idle";
            g_replayStatus = g_replayPath.empty() ? "No file selected" : "Ready to load";
        }

        static void SaveConfig()
        {
            LoadConfigOnce();
            for (int i = 0; i < kMaxKeys; i++)
            {
                char key[32];
                snprintf(key, sizeof(key), "inputrec.key%d", i);
                I18N::Prefs::SetInt(key, g_recordKeys[i].load());
            }
            for (int i = 0; i < kMaxReplayKeys; i++)
            {
                char key[32];
                snprintf(key, sizeof(key), "replay.key%d", i);
                I18N::Prefs::SetInt(key, g_replayKeys[i].load());
            }
            I18N::Prefs::SetInt("inputrec.on", g_recordOn.load() ? 1 : 0);
            I18N::Prefs::SetInt("replay.on", g_replayOn.load() ? 1 : 0);
            I18N::Prefs::SetInt("replay.lanes", g_replayLanes.load());
            I18N::Prefs::SetInt("replay.lead_ms", g_replayLeadMs.load());
            I18N::Prefs::SetStr("replay.path", g_replayPath.c_str());
            I18N::Prefs::Save();
        }

        static double NearestOffset(double songTime, int* lane)
        {
            double expected = 0.0;
            int chartLane = -1;
            if (lane) *lane = -1;
            if (!Chart4K::ProbeNearestNote(songTime, 0.25, &expected, &chartLane))
                return 0.0;
            if (lane) *lane = chartLane;
            return (songTime - expected) * 1000.0;
        }

        static void StartRecording(double songTime)
        {
            g_recordEvents.clear();
            g_recordEvents.reserve(8192);
            g_recordActive = true;
            g_wasPlaying = true;
            g_lastClock = songTime;
            g_leftPlayTick = 0;
            for (int i = 0; i < kMaxKeys; i++)
                g_keyWas[i] = (GetAsyncKeyState(g_recordKeys[i].load()) & 0x8000) != 0;
            g_recordStatus = "Recording";
            Log::Printf("[inputrec] start");
        }

        static bool SaveRecording(const char* reason)
        {
            if (!g_recordActive && g_recordEvents.empty())
                return false;
            const std::string dir = DefaultRecordDir();
            EnsureDirectory(dir);
            SYSTEMTIME st{};
            GetLocalTime(&st);
            char file[MAX_PATH * 2];
            snprintf(file, sizeof(file), "%s\\ADOFAI_%04d%02d%02d_%02d%02d%02d.adfr",
                     dir.c_str(), st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
            FILE* fp = nullptr;
            if (fopen_s(&fp, file, "wb") != 0 || !fp)
            {
                g_recordStatus = "Save failed";
                g_recordActive = false;
                Log::Printf("[inputrec] save failed: %s", file);
                return false;
            }
            fprintf(fp, "%s %d\n", kFileMagic, kFileVersion);
            fprintf(fp, "M|level|%s\n", Chart4K::ApiLevelName());
            fprintf(fp, "M|bpm|%.6f\n", Chart4K::ApiBpm());
            fprintf(fp, "M|events|%zu\n", g_recordEvents.size());
            fprintf(fp, "M|keys|");
            for (int i = 0; i < kMaxKeys; i++)
                fprintf(fp, "%s%d", i ? "," : "", g_recordKeys[i].load());
            fprintf(fp, "\n");
            for (const Event& e : g_recordEvents)
                fprintf(fp, "E|%.6f|%+.4f|%d|%d|%s\n",
                        e.actual, e.offsetMs, e.vk, e.lane, e.key);
            fclose(fp);
            g_lastFile = file;
            g_recordActive = false;
            char msg[512];
            snprintf(msg, sizeof(msg), "Saved %zu hits (%s)", g_recordEvents.size(), reason);
            g_recordStatus = msg;
            Log::Printf("[inputrec] saved %zu hits -> %s (%s)", g_recordEvents.size(), file, reason);
            return true;
        }

        static void PollRecordKeys(double songTime)
        {
            for (int i = 0; i < kMaxKeys; i++)
            {
                const int vk = g_recordKeys[i].load();
                const bool down = vk && (GetAsyncKeyState(vk) & 0x8000) != 0;
                if (down && !g_keyWas[i])
                {
                    Event e;
                    e.actual = songTime;
                    e.vk = vk;
                    e.offsetMs = NearestOffset(songTime, &e.lane);
                    KeyName(vk, e.key, sizeof(e.key));
                    g_recordEvents.push_back(e);
                }
                g_keyWas[i] = down;
            }
        }

        static uint64_t FileStamp(const char* path)
        {
            WIN32_FILE_ATTRIBUTE_DATA fd{};
            if (!path || !path[0] || !GetFileAttributesExA(path, GetFileExInfoStandard, &fd))
                return 0;
            return ((uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32) |
                   (uint64_t)fd.ftLastWriteTime.dwLowDateTime;
        }

        static bool LoadReplayFile()
        {
            g_replayEvents.clear();
            g_replayFileStamp = 0;
            if (g_replayPath.empty())
            {
                g_replayStatus = "No file selected";
                return false;
            }
            FILE* fp = nullptr;
            if (fopen_s(&fp, g_replayPath.c_str(), "rb") != 0 || !fp)
            {
                g_replayStatus = "File not found";
                return false;
            }
            char line[1024];
            bool magic = false;
            int laneMap[256];
            for (int i = 0; i < 256; i++) laneMap[i] = -1;
            const int lanes = g_replayLanes.load();
            for (int i = 0; i < lanes; i++)
            {
                const int vk = g_replayKeys[i].load();
                if (vk > 0 && vk < 256) laneMap[vk] = i;
            }
            std::vector<int> seenVk;
            while (fgets(line, sizeof(line), fp))
            {
                if (strncmp(line, kFileMagic, strlen(kFileMagic)) == 0)
                {
                    magic = true;
                    continue;
                }
                if (line[0] != 'E' || line[1] != '|')
                    continue;
                Event e;
                int vk = 0;
                char key[24] = {};
                if (sscanf_s(line + 2, "%lf|%lf|%d|%d|%23[^\r\n]",
                             &e.actual, &e.offsetMs, &vk, &e.lane,
                             key, (unsigned)sizeof(key)) < 5)
                    continue;
                if (vk <= 0 || vk >= 256)
                    continue;
                int lane = laneMap[vk];
                if (lane < 0)
                {
                    auto it = std::find(seenVk.begin(), seenVk.end(), vk);
                    const int ordinal = it == seenVk.end() ? (int)seenVk.size() : (int)(it - seenVk.begin());
                    lane = ordinal % lanes;
                    laneMap[vk] = lane;
                    seenVk.push_back(vk);
                }
                e.vk = vk;
                e.lane = lane;
                snprintf(e.key, sizeof(e.key), "%s", key);
                g_replayEvents.push_back(e);
            }
            fclose(fp);
            if (!magic)
            {
                g_replayEvents.clear();
                g_replayStatus = "Unsupported record file";
                return false;
            }
            std::sort(g_replayEvents.begin(), g_replayEvents.end(),
                      [](const Event& a, const Event& b) { return a.actual < b.actual; });
            g_replayFileStamp = FileStamp(g_replayPath.c_str());
            char msg[256];
            snprintf(msg, sizeof(msg), "Loaded %zu hits", g_replayEvents.size());
            g_replayStatus = msg;
            Log::Printf("[replay] loaded %zu hits from %s", g_replayEvents.size(), g_replayPath.c_str());
            return true;
        }

        static void DrawOverlay()
        {
            if (!g_replayOn.load() || g_replayEvents.empty() ||
                CheatState::ExitRequested.load(std::memory_order_relaxed))
                return;
            const bool playing = Chart4K::ApiPlaying();
            const double clock = Chart4K::RenderClockOff(0);
            if (!playing && !(clock > -0.05 && clock < g_replayEvents.back().actual + 0.4))
                return;
            ImGuiIO& io = ImGui::GetIO();
            if (io.DisplaySize.x < 100.f || io.DisplaySize.y < 100.f)
                return;

            const int lanes = g_replayLanes.load();
            const float boardW = std::min(io.DisplaySize.x * 0.86f, 1180.f);
            const float x0 = (io.DisplaySize.x - boardW) * 0.5f;
            const float y0 = io.DisplaySize.y * 0.075f;
            const float y1 = io.DisplaySize.y * 0.92f;
            const float laneW = boardW / (float)lanes;
            const double lead = (double)g_replayLeadMs.load() / 1000.0;
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + boardW, y1), IM_COL32(8, 9, 16, 168), 12.f);
            for (int i = 0; i < lanes; i++)
            {
                const float lx = x0 + laneW * (float)i;
                dl->AddLine(ImVec2(lx, y0), ImVec2(lx, y1), IM_COL32(255, 255, 255, 24), 1.f);
                char kn[24];
                KeyName(g_replayKeys[i].load(), kn, sizeof(kn));
                const ImVec2 ts = ImGui::CalcTextSize(kn);
                dl->AddText(ImVec2(lx + (laneW - ts.x) * 0.5f, y1 + 5.f),
                            IM_COL32(210, 220, 255, 190), kn);
            }
            dl->AddLine(ImVec2(x0, y1), ImVec2(x0 + boardW, y1), IM_COL32(125, 220, 255, 225), 2.5f);
            for (const Event& e : g_replayEvents)
            {
                const double dt = e.actual - clock;
                if (dt > lead || dt < -0.22)
                    continue;
                const float k = (float)(dt / lead);
                const float y = y1 - (y1 - y0) * k;
                const float lx = x0 + laneW * (float)std::clamp(e.lane, 0, lanes - 1);
                const ImU32 col = std::abs(e.offsetMs) <= 20.0 ? IM_COL32(140, 240, 255, 240)
                                : e.offsetMs < 0.0 ? IM_COL32(110, 178, 255, 235)
                                                   : IM_COL32(255, 180, 104, 235);
                dl->AddRectFilled(ImVec2(lx + 4.f, y - 6.f), ImVec2(lx + laneW - 4.f, y + 6.f), col, 6.f);
                dl->AddRect(ImVec2(lx + 4.f, y - 6.f), ImVec2(lx + laneW - 4.f, y + 6.f),
                            IM_COL32(255, 255, 255, 90), 6.f, 0, 1.f);
            }
        }

        static void Binder(const char* id, int* cap, std::atomic<int>* keys, int count)
        {
            using namespace UiKit;
            (void)id;
            if (!cap || !keys || count <= 0)
                return;
            if (*cap >= 0)
            {
                if ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0)
                {
                    *cap = -1;
                }
                else
                {
                    for (int vk = 1; vk < 256; vk++)
                    {
                        if (!KeyCapturable(vk) || (GetAsyncKeyState(vk) & 0x8000) == 0)
                            continue;
                        keys[*cap].store(vk);
                        *cap = -1;
                        SaveConfig();
                        break;
                    }
                }
            }
            const float gap = ImGui::GetStyle().ItemSpacing.x;
            const int perRow = count > 10 ? 8 : 5;
            const float width = std::max(38.f,
                (ImGui::GetContentRegionAvail().x - gap * (perRow - 1)) / (float)perRow);
            for (int i = 0; i < count; i++)
            {
                char label[32], name[24];
                KeyName(keys[i].load(), name, sizeof(name));
                snprintf(label, sizeof(label), "%s##%d", *cap == i ? "..." : name, i);
                if (Button(label, label, ImVec2(width, 30.f), *cap == i ? BTN_PRIMARY : BTN_NORMAL))
                    *cap = i;
                if (i + 1 < count && ((i + 1) % perRow) != 0)
                    ImGui::SameLine(0.f, gap);
            }
        }
    }

    void TickAndDrawOverlay()
    {
        LoadConfigOnce();
        const bool playing = Chart4K::ApiPlaying();
        const double clock = Chart4K::RenderClockOff(0);
        const DWORD now = GetTickCount();

        if (g_recordOn.load())
        {
            if (!playing)
                g_waitLeavePlay = false;
            if (playing && !g_recordActive && !g_waitLeavePlay)
                StartRecording(clock);
            if (g_recordActive)
            {
                if (clock + 0.75 < g_lastClock)
                {
                    SaveRecording("restart");
                    StartRecording(clock);
                }
                else
                {
                    PollRecordKeys(clock);
                    if (playing)
                    {
                        g_wasPlaying = true;
                        g_leftPlayTick = 0;
                        const double endT = Chart4K::ChartEndTime();
                        if (endT > 0.0 && clock >= endT + 0.12)
                        {
                            SaveRecording("song end");
                            g_waitLeavePlay = true;
                        }
                    }
                    else if (g_wasPlaying)
                    {
                        if (g_leftPlayTick == 0) g_leftPlayTick = now;
                        const double endT = Chart4K::ChartEndTime();
                        if (now - g_leftPlayTick >= kSongEndHoldMs ||
                            (endT > 0.0 && clock >= endT - 0.05))
                        {
                            SaveRecording("song end");
                            g_waitLeavePlay = true;
                        }
                    }
                    g_lastClock = clock;
                }
            }
        }
        else if (g_recordActive)
        {
            SaveRecording("disabled");
        }

        if (g_replayOn.load())
        {
            const uint64_t stamp = FileStamp(g_replayPath.c_str());
            if (g_replayPath.empty())
                g_replayStatus = "No file selected";
            else if (!ReplayLoaded() || (stamp && stamp != g_replayFileStamp))
                LoadReplayFile();
        }
        DrawOverlay();
    }

    void Shutdown()
    {
        if (g_recordActive)
            SaveRecording("shutdown");
    }

    bool RecordingEnabled() { LoadConfigOnce(); return g_recordOn.load(); }
    void SetRecordingEnabled(bool on)
    {
        LoadConfigOnce();
        g_recordOn.store(on);
        if (!on && g_recordActive) SaveRecording("disabled");
        SaveConfig();
    }
    bool RecordingActive() { return g_recordActive; }
    int RecordedEventCount() { return (int)g_recordEvents.size(); }
    const char* RecordStatus() { LoadConfigOnce(); return g_recordStatus.c_str(); }
    const char* LastSavedFile() { LoadConfigOnce(); return g_lastFile.c_str(); }

    bool ReplayEnabled() { LoadConfigOnce(); return g_replayOn.load(); }
    void SetReplayEnabled(bool on)
    {
        LoadConfigOnce();
        g_replayOn.store(on);
        if (on) LoadReplayFile();
        SaveConfig();
    }
    bool ReplayLoaded() { return !g_replayEvents.empty(); }
    int ReplayEventCount() { return (int)g_replayEvents.size(); }
    void ReplayStats(float* averageMs, int* earlyPercent, int* latePercent)
    {
        double sum = 0.0;
        int early = 0, late = 0;
        for (const Event& e : g_replayEvents)
        {
            sum += e.offsetMs;
            if (e.offsetMs < -5.0) early++;
            else if (e.offsetMs > 5.0) late++;
        }
        if (averageMs) *averageMs = g_replayEvents.empty() ? 0.f : (float)(sum / (double)g_replayEvents.size());
        if (earlyPercent) *earlyPercent = g_replayEvents.empty() ? 0 : (int)std::lround(100.0 * early / (double)g_replayEvents.size());
        if (latePercent) *latePercent = g_replayEvents.empty() ? 0 : (int)std::lround(100.0 * late / (double)g_replayEvents.size());
    }
    const char* ReplayStatus() { LoadConfigOnce(); return g_replayStatus.c_str(); }
    const char* ReplayPath() { LoadConfigOnce(); return g_replayPath.c_str(); }
    void SetReplayPath(const char* path)
    {
        LoadConfigOnce();
        g_replayPath = path ? path : "";
        g_replayFileStamp = 0;
        g_replayEvents.clear();
        g_replayStatus = g_replayPath.empty() ? "No file selected" : "Ready to load";
        SaveConfig();
    }
    void ReloadReplay() { LoadConfigOnce(); LoadReplayFile(); }

    int RecordKeyGet(int slot) { LoadConfigOnce(); return (slot >= 0 && slot < kMaxKeys) ? g_recordKeys[slot].load() : 0; }
    void RecordKeySet(int slot, int vk)
    {
        LoadConfigOnce();
        if (slot >= 0 && slot < kMaxKeys && KeyCapturable(vk))
        {
            g_recordKeys[slot].store(vk);
            SaveConfig();
        }
    }
    int ReplayLaneCount() { LoadConfigOnce(); return g_replayLanes.load(); }
    void ReplayLaneCountSet(int count)
    {
        LoadConfigOnce();
        g_replayLanes.store(std::clamp(count, 4, kMaxReplayKeys));
        SaveConfig();
        if (g_replayOn.load()) LoadReplayFile();
    }
    int ReplayKeyGet(int slot) { LoadConfigOnce(); return (slot >= 0 && slot < kMaxReplayKeys) ? g_replayKeys[slot].load() : 0; }
    void ReplayKeySet(int slot, int vk)
    {
        LoadConfigOnce();
        if (slot >= 0 && slot < kMaxReplayKeys && KeyCapturable(vk))
        {
            g_replayKeys[slot].store(vk);
            SaveConfig();
            if (g_replayOn.load()) LoadReplayFile();
        }
    }
    int ReplayLeadMs() { LoadConfigOnce(); return g_replayLeadMs.load(); }
    void ReplayLeadMsSet(int ms)
    {
        LoadConfigOnce();
        g_replayLeadMs.store(std::clamp(ms, 800, 6000));
        SaveConfig();
    }

    void DrawRecordKeyBinder(const char* id)
    {
        LoadConfigOnce();
        Binder(id, &g_keyCapRecord, g_recordKeys, kMaxKeys);
    }
    void DrawReplayKeyBinder(const char* id)
    {
        LoadConfigOnce();
        Binder(id, &g_keyCapReplay, g_replayKeys, g_replayLanes.load());
    }
}
