#include "Chart4K.h"
#include "ChartCore.h"
#include "RenderHook.h"
#include "GameBridge.h"
#include "Lang.h"
#include "StreamMode.h"
#include "UiKit.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace Chart4K
{
    enum TaikoText { Title, Description, HubHint, Speed, Offset, Dim, Size,
        Legend, InputHint, Display, Feedback, Combo, Accuracy, Perfect, Good, Miss, Count };

    static const char* Text(TaikoText key)
    {
        static const int ids[Count] = {
            I18N::Register("Taiko 鼓轨", "Taiko 鼓軌", "Taiko drum track", "Taiko ドラムレーン", "Taiko — барабанная дорожка"),
            I18N::Register("以横向鼓轨辅助读谱。音符从右向左移动，到达判定圈时按键；击打、长按和成绩由冰与火判定。",
                "以橫向鼓軌輔助讀譜。音符從右向左移動，到達判定圈時按鍵；擊打、長按和成績由冰與火判定。",
                "Read ADOFAI rhythms on a horizontal drum track. Strike as notes reach the ring. ADOFAI handles hits, holds and scores.",
                "横レーンで ADOFAI のリズムを読む補助表示です。ノーツが判定枠に届いたら叩きます。打撃・長押し・成績は ADOFAI が判定します。",
                "Читайте ритм ADOFAI на горизонтальной дорожке. Нажимайте, когда нота достигает кольца. Удары, удержания и оценки определяет ADOFAI."),
            I18N::Register("横向读谱 · 冰与火原生击打", "橫向讀譜 · 冰與火原生擊打", "Horizontal sightreading · native ADOFAI input", "横レーン読譜 · ADOFAI の入力", "Горизонтальное чтение · ввод ADOFAI"),
            I18N::Register("滚动速度", "捲動速度", "Scroll speed", "スクロール速度", "Скорость прокрутки"),
            I18N::Register("显示偏移", "顯示偏移", "Display offset", "表示オフセット", "Смещение отображения"),
            I18N::Register("背景压暗", "背景壓暗", "Background dim", "背景の暗さ", "Затемнение фона"),
            I18N::Register("鼓轨尺寸", "鼓軌尺寸", "Track size", "レーンの大きさ", "Размер дорожки"),
            I18N::Register("红 Don / 蓝 Kat 提示转向；长条提示长按", "紅 Don / 藍 Kat 提示轉向；長條提示長按",
                "Red Don / blue Kat show direction; tails show holds", "赤ドン・青カッで回転方向、長いノーツで長押しを表示", "Красный Don / синий Kat — направление; хвосты — удержания"),
            I18N::Register("按冰与火允许的任意键击打，无需区分红蓝键位。长按跟随游戏规则。判定、连击和准确率取自游戏；显示偏移只校正鼓轨音画同步。",
                "按冰與火允許的任意鍵擊打，無需區分紅藍鍵位。長按跟隨遊戲規則。判定、連擊和準確率取自遊戲；顯示偏移只校正鼓軌音畫同步。",
                "Use any hit key accepted by ADOFAI; red and blue need no separate keys. Follow ADOFAI hold rules. Judgements, combo and accuracy come from the game. Display offset adjusts visual timing.",
                "ADOFAI が受け付ける任意のキーで叩きます。赤と青の打ち分けは不要です。長押しはゲームのルールに従います。判定・コンボ・精度はゲームから取得し、表示オフセットは音と映像を調整します。",
                "Используйте любую клавишу удара ADOFAI; отдельные клавиши для цветов не нужны. Удержания следуют правилам игры. Оценки, комбо и точность берутся из игры. Смещение меняет только отображение."),
            I18N::Register("鼓轨显示", "鼓軌顯示", "Track display", "レーン表示", "Отображение дорожки"),
            I18N::Register("击打反馈", "擊打回饋", "Hit feedback", "打撃フィードバック", "Отклик ударов"),
            I18N::Register("连击", "連擊", "Combo", "コンボ", "Комбо"),
            I18N::Register("准确率", "準確率", "Accuracy", "精度", "Точность"),
            I18N::Register("PERFECT", "PERFECT", "PERFECT", "PERFECT", "PERFECT"),
            I18N::Register("GOOD", "GOOD", "GOOD", "GOOD", "GOOD"),
            I18N::Register("MISS", "MISS", "MISS", "MISS", "MISS")
        };
        return I18N::Tr(ids[key]);
    }

    const char* TaikoPageTitle() { return Text(Title); }
    const char* TaikoHubHint() { return Text(HubHint); }
    const char* ModeDescTaiko() { return Text(Description); }

    void DrawTaikoSettingsPage()
    {
        BeginCard4K("##taiko_main", 0.f);
        bool enabled = ModeSettingGet(kModeTaiko, 0) != 0;
        if (TitleToggleRow("##taiko_enable", 19.f, Text(Title), &enabled))
            ModeSettingSet(kModeTaiko, 0, enabled ? 1 : 0);
        UiKit::CardHint(Text(Description));
        EndCard4K();
        UiKit::Space();

        BeginCard4K("##taiko_display", 0.f);
        UiKit::CardTitle(Text(Display), nullptr);
        int speed = ModeSettingGet(kModeTaiko, 1);
        if (UiKit::SliderIntRow("##taiko_speed", Text(Speed), &speed, 1, 12))
            ModeSettingSet(kModeTaiko, 1, speed);
        int offset = ModeSettingGet(kModeTaiko, 2);
        if (UiKit::SliderIntRow("##taiko_offset", Text(Offset), &offset, -300, 300, "%d ms"))
            ModeSettingSet(kModeTaiko, 2, offset);
        int scale = TaikoScaleGet();
        if (UiKit::SliderIntRow("##taiko_scale", Text(Size), &scale, 70, 140, "%d%%"))
            TaikoScaleSet(scale);
        int dim = TaikoDimGet();
        if (UiKit::SliderIntRow("##taiko_dim", Text(Dim), &dim, 0, 100, "%d%%"))
            TaikoDimSet(dim);
        ImGui::Dummy(ImVec2(0, 0));
        EndCard4K();
        UiKit::Space();

        BeginCard4K("##taiko_feedback", 0.f);
        UiKit::CardTitle(Text(Feedback), nullptr);
        bool effects = GlobalSettingGet(28) != 0;
        if (UiKit::CheckRow("##taiko_effects", I18N::Tr(I18N::LBL_HITFX), &effects))
            GlobalSettingSet(28, effects);
        bool judgement = GlobalSettingGet(29) != 0;
        if (UiKit::CheckRow("##taiko_judgement", I18N::Tr(I18N::LBL_JUDGE), &judgement))
            GlobalSettingSet(29, judgement);
        UiKit::CardHint(Text(Legend));
        UiKit::CardHint(Text(InputHint));
        EndCard4K();
    }

    static ImU32 WithAlpha(ImU32 color, int alpha)
    {
        return (color & 0x00ffffffu) | ((ImU32)std::clamp(alpha, 0, 255) << 24);
    }

    void DrawTaikoOverlay(double clock)
    {
        RenderHook_SetCaptureWanted(false);
        CheatState::Status status;
        GameBridge::GetStatusSnapshot(&status);
        if (!status.bridgeReady || !status.controllerAlive || status.state < 0 || status.state >= 5 ||
            (!status.gameworld && (status.state < 1 || status.state > 4))) return;
        float width = 1280.f, height = 720.f;
        RenderHook::GetGameWindowSize(&width, &height);
        if (width < 200.f || height < 200.f) return;
        const UiKit::Theme& theme = UiKit::Th();
        const float unit = std::max(.65f, height / 720.f);
        const float scale = TaikoScaleGet() / 100.f;
        const float radius = 24.f * unit * scale;
        const float trackH = 132.f * unit * scale;
        const float left = width * .06f;
        const float right = width * .94f;
        const float top = std::max(90.f * unit, height * .16f);
        const float centerY = top + trackH * .57f;
        const float judgeX = left + 110.f * unit * scale;
        const double preempt = 4.6 / (double)std::max(1, ModeSettingGet(kModeTaiko, 1));
        const float travel = (right - judgeX - radius * 2.f) / (float)preempt;

        static int lastTotal = -1, lastFloor = -1, lastMargin = -1;
        static double lastSong = -1e9, hitWall = -1e9;
        const double song = ApiSongTime();
        const double wall = ImGui::GetTime();
        if (status.hitTotal < lastTotal || status.floorIndex < lastFloor || song < lastSong - .35)
        {
            hitWall = -1e9;
            lastMargin = -1;
        }
        else if (lastTotal >= 0 && status.hitTotal > lastTotal && !status.paused)
        {
            lastMargin = status.lastHitMargin;
            hitWall = wall;
        }
        lastTotal = status.hitTotal;
        lastFloor = status.floorIndex;
        lastSong = song;

        ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::Begin("##taiko_overlay", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
            ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
            ImGuiWindowFlags_NoBringToFrontOnFocus);
        StreamMode::MarkWindow("##taiko_overlay", StreamMode::EL_TRACK);
        ImGui::BringWindowToDisplayBack(ImGui::GetCurrentWindow());
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(ImVec2(0, 0), ImVec2(width, height),
            WithAlpha(theme.winBg, TaikoDimGet() * 255 / 100));
        draw->AddRectFilled(ImVec2(left, top), ImVec2(right, top + trackH), WithAlpha(theme.cardBg, 225), 6.f * unit);
        draw->AddRect(ImVec2(left, top), ImVec2(right, top + trackH), theme.line, 6.f * unit, 0, unit);
        draw->AddRectFilled(ImVec2(left + 16.f * unit, top + 13.f * unit),
            ImVec2(left + 19.f * unit, top + 29.f * unit), theme.accent, unit);
        draw->AddText(ImGui::GetFont(), 17.f * unit, ImVec2(left + 27.f * unit, top + 12.f * unit), theme.text, Text(Title));
        draw->AddLine(ImVec2(left + 16.f * unit, top + 38.f * unit),
            ImVec2(right - 16.f * unit, top + 38.f * unit), UiKit::A(theme.line, .7f), unit);
        draw->AddLine(ImVec2(judgeX, centerY), ImVec2(right - 18.f * unit, centerY),
            UiKit::A(theme.line, .65f), 2.f * unit);
        draw->AddCircleFilled(ImVec2(judgeX, centerY), radius * 1.24f, theme.rowBgSel, 48);
        draw->AddCircle(ImVec2(judgeX, centerY), radius * 1.24f, theme.text, 48, 2.8f * unit);
        draw->AddCircle(ImVec2(judgeX, centerY), radius * 1.47f, UiKit::A(theme.accent, .42f), 48, 2.f * unit);
        draw->AddLine(ImVec2(judgeX, centerY - radius * 1.75f), ImVec2(judgeX, centerY - radius * 1.5f), theme.accent, 3.f * unit);
        draw->AddLine(ImVec2(judgeX, centerY + radius * 1.5f), ImVec2(judgeX, centerY + radius * 1.75f), theme.accent, 3.f * unit);

        static std::vector<TaikoHit> hits(4096);
        const int count = TaikoNotes(hits.data(), (int)hits.size(), clock - preempt, clock + preempt);
        draw->PushClipRect(ImVec2(judgeX - radius * 1.6f, top + 40.f * unit), ImVec2(right - 12.f * unit, top + trackH - 8.f * unit), true);
        for (int index = count - 1; index >= 0; index--)
        {
            const TaikoHit& hit = hits[index];
            const double dt = hit.t - clock;
            if ((hit.state != 0 && dt + hit.hold < 0.0) || dt + hit.hold < -preempt || dt > preempt) continue;
            const float x = judgeX + (float)dt * travel;
            const bool blue = (hit.color & 1) != 0;
            const ImU32 color = blue ? IM_COL32(110, 175, 219, 255) : IM_COL32(224, 120, 131, 255);
            if (hit.hold > 0.f)
            {
                const float tailX = x + hit.hold * travel;
                draw->AddRectFilled(ImVec2(x, centerY - radius * .38f), ImVec2(tailX, centerY + radius * .38f),
                    UiKit::A(color, .35f), radius * .38f);
                draw->AddLine(ImVec2(x, centerY), ImVec2(tailX, centerY), color, 3.f * unit);
            }
            draw->AddCircleFilled(ImVec2(x, centerY), radius + 2.f * unit, theme.rowBgSel, 40);
            draw->AddCircleFilled(ImVec2(x, centerY), radius, color, 40);
            draw->AddCircle(ImVec2(x, centerY), radius, UiKit::A(theme.text, .85f), 40, 1.8f * unit);
            if (blue) draw->AddCircle(ImVec2(x, centerY), radius * .50f, theme.textOn, 32, 2.5f * unit);
            else draw->AddCircleFilled(ImVec2(x, centerY), radius * .18f, theme.textOn, 20);
        }
        draw->PopClipRect();

        const double age = wall - hitWall;
        if (lastMargin >= 0 && age >= 0.0 && age < .45 && !status.paused)
        {
            const bool perfect = (lastMargin >= 2 && lastMargin <= 4) || lastMargin == 10;
            const bool good = lastMargin == 1 || lastMargin == 5;
            const ImU32 color = perfect ? theme.good : (good ? theme.warn : theme.bad);
            const float fade = (float)(1.0 - age / .45);
            if (GlobalSettingGet(28))
            {
                draw->AddCircleFilled(ImVec2(judgeX, centerY), radius * 1.15f, UiKit::A(color, .22f * fade), 48);
                draw->AddCircle(ImVec2(judgeX, centerY), radius * (1.3f + (float)age * 2.f),
                    UiKit::A(color, fade), 48, 3.f * unit * fade);
            }
            if (GlobalSettingGet(29))
            {
                const char* label = Text(perfect ? Perfect : (good ? Good : Miss));
                const float textWidth = ImGui::GetFont()->CalcTextSizeA(18.f * unit, FLT_MAX, 0.f, label).x;
                draw->AddText(ImGui::GetFont(), 18.f * unit,
                    ImVec2(judgeX - textWidth * .5f, top + trackH + 12.f * unit), UiKit::A(color, fade), label);
            }
        }

        char hud[128];
        snprintf(hud, sizeof(hud), "%s  %d   /   %s  %.2f%%", Text(Combo), status.combo,
            Text(Accuracy), status.hitTotal > 0 ? status.percentAcc * 100.f : 100.f);
        const float hudSize = 15.f * unit;
        const float hudWidth = ImGui::GetFont()->CalcTextSizeA(hudSize, FLT_MAX, 0.f, hud).x;
        draw->AddText(ImGui::GetFont(), hudSize, ImVec2(right - hudWidth - 16.f * unit, top + 13.f * unit), theme.textDim, hud);
        draw->AddText(ImGui::GetFont(), 13.f * unit, ImVec2(left + 16.f * unit, top + trackH + 43.f * unit), theme.textDim, Text(Legend));
        ImGui::End();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();
    }
}
