#include "MuseInput.h"
#include "CheatState.h"
#include "Lang.h"
#include "UiKit.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <mutex>
#include <string>

namespace MuseInput
{
    static std::mutex mutex;
    static std::vector<int> bindings[2];
    static std::array<bool, 256> down = {};
    static std::vector<Press> pending;
    static bool loaded = false, accepting = false;
    static int captureLane = -1;
    static int captureIndex = -1, selectedIndex[2] = {-1, -1};
    static bool editing[2] = {false, false};
    static int settingsFrame = -10;
    static std::vector<int> drafts[2];
    static std::array<bool, 256> captureDown = {};

    static bool Valid(int key)
    {
        return key >= VK_BACK && key < 255 && key != VK_ESCAPE && key != VK_INSERT && key != VK_END &&
            key != VK_LWIN && key != VK_RWIN && key != VK_SHIFT && key != VK_CONTROL && key != VK_MENU;
    }

    static void Load()
    {
        if (loaded) return;
        loaded = true;
        const char* names[] = { "muse.ground.keys", "muse.air.keys" };
        const char* defaults[] = { "70,71", "68,83" };
        for (int lane = 0; lane < 2; lane++)
        {
            char text[2048];
            I18N::Prefs::GetStr(names[lane], text, sizeof(text), defaults[lane]);
            char* current = text;
            while (*current)
            {
                char* end = nullptr;
                const long value = strtol(current, &end, 10);
                if (end == current) { current++; continue; }
                if (Valid((int)value) && std::find(bindings[lane].begin(), bindings[lane].end(), value) == bindings[lane].end() &&
                    (lane == 0 || std::find(bindings[0].begin(), bindings[0].end(), value) == bindings[0].end()))
                    bindings[lane].push_back((int)value);
                current = end;
            }
        }
    }

    std::vector<int> Keys(int lane)
    {
        std::lock_guard<std::mutex> lock(mutex);
        Load();
        return lane >= 0 && lane < 2 ? bindings[lane] : std::vector<int>{};
    }

    void SetKeys(int lane, const std::vector<int>& keys)
    {
        if (lane < 0 || lane > 1) return;
        std::lock_guard<std::mutex> lock(mutex);
        Load();
        bindings[lane].clear();
        for (int key : keys)
            if (Valid(key) && std::find(bindings[lane].begin(), bindings[lane].end(), key) == bindings[lane].end())
            {
                bindings[lane].push_back(key);
                auto& other = bindings[1 - lane];
                other.erase(std::remove(other.begin(), other.end(), key), other.end());
            }
        pending.clear();
        accepting = false;
        for (int group = 0; group < 2; group++)
        {
            std::string encoded;
            for (int key : bindings[group]) { if (!encoded.empty()) encoded += ','; encoded += std::to_string(key); }
            I18N::Prefs::SetStr(group == 0 ? "muse.ground.keys" : "muse.air.keys", encoded.c_str());
        }
        I18N::Prefs::Save();
    }

    static void Update(int key, bool pressed)
    {
        if (key <= 0 || key >= 256) return;
        if (pressed && !down[key] && accepting)
        {
            const bool ground = std::find(bindings[0].begin(), bindings[0].end(), key) != bindings[0].end();
            const bool air = std::find(bindings[1].begin(), bindings[1].end(), key) != bindings[1].end();
            if ((ground || air) && pending.size() < 1024) pending.push_back({ground, air});
        }
        down[key] = pressed;
    }

    void OnKey(int key, bool pressed)
    {
        std::lock_guard<std::mutex> lock(mutex);
        Update(key, pressed);
    }

    void Reset()
    {
        std::lock_guard<std::mutex> lock(mutex);
        accepting = false;
        pending.clear();
    }

    static bool Focused()
    {
        DWORD foregroundProcess = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
        return foregroundProcess == GetCurrentProcessId();
    }

    static void Synchronize()
    {
        pending.clear();
        for (int key = 1; key < 256; key++) down[key] = (GetAsyncKeyState(key) & 0x8000) != 0;
    }

    static void SampleKeys()
    {
        for (const auto& group : bindings)
            for (int key : group) Update(key, (GetAsyncKeyState(key) & 0x8000) != 0);
    }

    void Sample(bool allowed)
    {
        allowed = allowed && Focused();
        std::lock_guard<std::mutex> lock(mutex);
        if (!allowed)
        {
            accepting = false;
            pending.clear();
        }
        else if (accepting) SampleKeys();
    }

    std::vector<Press> Poll(bool allowed)
    {
        const bool menuVisible = CheatState::MenuVisible.load(std::memory_order_relaxed);
        const bool settingsVisible = settingsFrame >= ImGui::GetFrameCount() - 1;
        if (!menuVisible || !settingsVisible) captureLane = -1;
        const bool editingKeys = menuVisible && settingsVisible && (editing[0] || editing[1]);
        allowed = allowed && Focused() && !editingKeys && !(menuVisible && ImGui::GetIO().WantTextInput);
        std::lock_guard<std::mutex> lock(mutex);
        Load();
        if (!allowed || !accepting)
        {
            Synchronize();
            accepting = allowed;
            return {};
        }
        SampleKeys();
        std::vector<Press> result;
        result.swap(pending);
        return result;
    }

    static std::string KeyName(int key)
    {
        if (key >= 'A' && key <= 'Z') return std::string(1, (char)key);
        if (key >= '0' && key <= '9') return std::string(1, (char)key);
        wchar_t name[128] = {};
        UINT scan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC_EX);
        LONG parameter = (LONG)((scan & 0xff) << 16);
        if (scan & 0xff00) parameter |= 1 << 24;
        GetKeyNameTextW(parameter, name, 128);
        char encoded[512] = {};
        WideCharToMultiByte(CP_UTF8, 0, name, -1, encoded, sizeof(encoded), nullptr, nullptr);
        return encoded[0] ? encoded : "VK " + std::to_string(key);
    }

    void DrawSettings()
    {
        settingsFrame = ImGui::GetFrameCount();
        static const int title = I18N::Register("动作键位", "動作鍵位", "Action keys", "アクションキー", "Клавиши действий");
        static const int laneNames[] = {
            I18N::Register("地面控制", "地面控制", "Ground controls", "地上操作", "Управление на земле"),
            I18N::Register("空中控制", "空中控制", "Air controls", "空中操作", "Управление в воздухе")
        };
        static const int add = I18N::Register("添加按键", "新增按鍵", "Add key", "キーを追加", "Добавить клавишу");
        static const int remove = I18N::Register("移除", "移除", "Remove", "削除", "Удалить");
        static const int empty = I18N::Register("尚未绑定", "尚未綁定", "No keys bound", "未割り当て", "Клавиши не назначены");
        static const int hint = I18N::Register(
            "点击修改后选择键帽并按新键；＋ 添加，移除删除选中键，确定保存，取消放弃。两层可自由增删键位，同键归属最后保存的层。地面键地面攻击，空中键跳跃，两层同按双押；无音符也能空挥，按住不连打。",
            "點擊修改後選擇鍵帽並按新鍵；＋ 新增，移除刪除選中鍵，確定儲存，取消放棄。兩層可自由增刪鍵位，同鍵歸屬最後儲存的層。地面鍵地面攻擊，空中鍵跳躍，兩層同按雙押；無音符也能空揮，按住不連打。",
            "Edit, select a keycap and press a new key. + adds, Remove deletes the selected key, OK saves, Cancel discards. Both lanes allow any number of distinct keys; the last saved lane owns a shared key. Ground attacks, air jumps, both perform a double attack. Empty swings work; holding never repeats.",
            "編集でキーを選び、新しいキーを押します。＋で追加、削除で選択キーを消し、OKで保存、キャンセルで破棄します。両レーンに自由に追加でき、同じキーは最後に保存したレーンへ移ります。地上攻撃・ジャンプ・同時攻撃が可能。ノーツなしでも空振りでき、長押しは連打しません。",
            "Нажмите Изменить, выберите клавишу и нажмите новую. + добавляет, Удалить убирает выбранную, OK сохраняет, Отмена отменяет. Число разных клавиш не ограничено слотами; общая клавиша принадлежит последнему сохранённому уровню. Земля атакует, воздух прыгает, обе — двойной удар. Можно бить без нот; удержание не повторяется.");
        static const int captureHint = I18N::Register("Esc 取消录入 · Insert / End 为菜单热键", "Esc 取消錄入 · Insert / End 為選單熱鍵", "Esc cancels binding · Insert / End are menu hotkeys", "Esc で登録中止 · Insert / End はメニュー用", "Esc отменяет ввод · Insert / End — клавиши меню");
        if (!CheatState::MenuVisible.load(std::memory_order_relaxed)) captureLane = -1;
        const auto beginCapture = [](int lane, int index) {
            captureLane = lane;
            captureIndex = index;
            selectedIndex[lane] = index;
            for (int key = 1; key < 256; key++) captureDown[key] = (GetAsyncKeyState(key) & 0x8000) != 0;
            Reset();
        };
        UiKit::BeginCard("##muse_keys");
        UiKit::CardTitle(I18N::Tr(title), nullptr);
        for (int lane = 0; lane < 2; lane++)
        {
            ImGui::PushID(lane);
            const auto keys = Keys(lane);
            const float labelWidth = UiKit::LabelCol({I18N::Tr(laneNames[0]), I18N::Tr(laneNames[1])}, 95.f);
            const ImVec2 rowStart = ImGui::GetCursorScreenPos();
            const float rowRight = rowStart.x + ImGui::GetContentRegionAvail().x;
            UiKit::Text("%s", I18N::Tr(laneNames[lane]));
            const float contentX = rowStart.x + std::min(labelWidth, ImGui::GetContentRegionAvail().x * .35f);
            ImGui::SameLine();
            ImGui::SetCursorScreenPos(ImVec2(contentX, rowStart.y));
            if (!editing[lane])
            {
                const float editWidth = std::max(56.f, ImGui::CalcTextSize(I18N::Tr(I18N::LBL_EDIT)).x + 20.f);
                const float restoreWidth = std::max(90.f, ImGui::CalcTextSize(I18N::Tr(I18N::LBL_RESTORE)).x + 20.f);
                if (UiKit::Button("##edit", I18N::Tr(I18N::LBL_EDIT), ImVec2(editWidth, 24)))
                {
                    drafts[lane] = keys;
                    editing[lane] = true;
                    editing[1 - lane] = false;
                    selectedIndex[lane] = -1;
                    captureLane = -1;
                    Reset();
                }
                ImGui::SameLine();
                if (UiKit::Button("##defaults", I18N::Tr(I18N::LBL_RESTORE), ImVec2(restoreWidth, 24)))
                {
                    SetKeys(lane, lane == 0 ? std::vector<int>{'F', 'G'} : std::vector<int>{'D', 'S'});
                    captureLane = -1;
                }
                std::string summary;
                for (int key : keys) { if (!summary.empty()) summary += "  "; summary += KeyName(key); }
                const float textX = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x;
                if (textX + 60.f < rowRight)
                {
                    ImGui::SameLine();
                    UiKit::TextWrapCol(UiKit::Th().textDim, "%s", keys.empty() ? I18N::Tr(empty) : summary.c_str());
                }
                else
                {
                    ImGui::SetCursorScreenPos(ImVec2(contentX, ImGui::GetCursorScreenPos().y));
                    UiKit::TextWrapCol(UiKit::Th().textDim, "%s", keys.empty() ? I18N::Tr(empty) : summary.c_str());
                }
            }
            else
            {
                const float right = rowRight;
                for (size_t index = 0; index <= drafts[lane].size(); index++)
                {
                    ImGui::PushID((int)index);
                    const bool adding = index == drafts[lane].size();
                    const std::string name = adding ? "+" : KeyName(drafts[lane][index]);
                    const float width = std::clamp(ImGui::CalcTextSize(name.c_str()).x + 18.f, 40.f, 120.f);
                    if (index > 0)
                    {
                        if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right) ImGui::SameLine();
                        else ImGui::SetCursorScreenPos(ImVec2(contentX, ImGui::GetCursorScreenPos().y));
                    }
                    if (UiKit::KeyBox("##key", name.c_str(), captureLane == lane && captureIndex == (int)index, ImVec2(width, 24)))
                    {
                        if (captureLane == lane && captureIndex == (int)index) captureLane = -1;
                        else beginCapture(lane, (int)index);
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", adding ? I18N::Tr(add) : I18N::Tr(I18N::LBL_PRESSKEY));
                    ImGui::PopID();
                }
                ImGui::SetCursorScreenPos(ImVec2(contentX, ImGui::GetCursorScreenPos().y + 3.f));
                const int selected = selectedIndex[lane];
                ImGui::BeginDisabled(selected < 0 || selected >= (int)drafts[lane].size());
                if (UiKit::Button("##remove", I18N::Tr(remove), ImVec2(std::max(65.f, ImGui::CalcTextSize(I18N::Tr(remove)).x + 20.f), 24)))
                {
                    drafts[lane].erase(drafts[lane].begin() + selected);
                    captureLane = -1;
                    selectedIndex[lane] = -1;
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (UiKit::Button("##ok", I18N::Tr(I18N::LBL_OK), ImVec2(70, 24), UiKit::BTN_PRIMARY))
                {
                    SetKeys(lane, drafts[lane]);
                    editing[lane] = false;
                    captureLane = -1;
                }
                ImGui::SameLine();
                if (UiKit::Button("##cancel", I18N::Tr(I18N::LBL_CANCEL), ImVec2(std::max(70.f, ImGui::CalcTextSize(I18N::Tr(I18N::LBL_CANCEL)).x + 20.f), 24)))
                {
                    editing[lane] = false;
                    captureLane = -1;
                }
                if (captureLane == lane)
                {
                    ImGui::SetCursorScreenPos(ImVec2(contentX, ImGui::GetCursorScreenPos().y));
                    UiKit::TextCol(UiKit::Th().accent, "%s", I18N::Tr(I18N::LBL_PRESSNEW));
                }
            }
            ImGui::PopID();
            UiKit::Space();
        }
        UiKit::CardHint(I18N::Tr(hint));
        if (captureLane >= 0) UiKit::CardHint(I18N::Tr(captureHint));
        if (captureLane >= 0)
            for (int key = 1; key < 256; key++)
            {
                const bool pressed = (GetAsyncKeyState(key) & 0x8000) != 0;
                if (pressed && !captureDown[key])
                {
                    if (key == VK_ESCAPE) { captureLane = -1; break; }
                    if (Valid(key))
                    {
                        auto& keys = drafts[captureLane];
                        const auto duplicate = std::find(keys.begin(), keys.end(), key);
                        if (duplicate != keys.end() && (int)(duplicate - keys.begin()) != captureIndex)
                        {
                            captureDown[key] = pressed;
                            continue;
                        }
                        if (captureIndex == (int)keys.size()) keys.push_back(key);
                        else if (captureIndex >= 0 && captureIndex < (int)keys.size()) keys[captureIndex] = key;
                        captureLane = -1;
                        break;
                    }
                }
                captureDown[key] = pressed;
            }
        UiKit::EndCard();
    }
}
