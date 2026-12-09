#include "ChartNative.h"
#include "Lang.h"
#include "UiKit.h"
#include "MuseSkin.h"
#include "MuseInput.h"
#include <cmath>
#include <map>
#include <string>

namespace Chart4K
{
    const char* MuseDashTitle()
    {
        static const int id = I18N::Register("喵斯快跑", "喵斯快跑", "Muse Dash", "Muse Dash", "Muse Dash");
        return I18N::Tr(id);
    }
    const char* MuseDashDescription()
    {
        static const int id = I18N::Register(
            "将冰与火节奏变成空中与地面两层敌人，向左抵达角色时击打。转向和节奏音组决定分层，长按显示音符链，多押显示连击次数。",
            "將冰與火節奏變成空中與地面兩層敵人，向左抵達角色時擊打。轉向與節奏音組決定分層，長按顯示音符鏈，多押顯示連擊次數。",
            "Convert ADOFAI rhythms into air and ground enemies. Strike when they reach the runner. Direction and rhythm groups choose lanes; trails show holds and badges show multiple taps.",
            "ADOFAI のリズムを空中と地上の敵に変換します。キャラクターに届いたら叩きます。方向とリズムのまとまりでレーンを選び、長押しは音符の列、連打は回数で表示します。",
            "Ритм ADOFAI превращается во врагов в воздухе и на земле. Нажимайте, когда они достигают героя. Направление и ритмические группы задают уровень; цепочки — удержания, значки — число нажатий.");
        return I18N::Tr(id);
    }
    const char* MuseDashHint()
    {
        static const int id = I18N::Register("空中 / 地面双层读谱 · 冰与火原生判定", "空中 / 地面雙層讀譜 · 冰與火原生判定",
            "Air / ground rhythm cues · ADOFAI judges every hit", "空中・地上の読譜 · 判定は ADOFAI", "Ритм в воздухе и на земле · оценка ADOFAI");
        return I18N::Tr(id);
    }

    void GenerateMuseDash(std::vector<NativeVisualNote>& notes, int style)
    {
        double holdUntil[2] = { -1e9, -1e9 };
        int burst = 0;
        int phrase = 0;
        style = std::clamp(style, 0, 5);
        for (size_t index = 0; index < notes.size(); index++)
        {
            NativeVisualNote& note = notes[index];
            const double gap = index > 0 ? note.time - notes[index - 1].time : 1.0;
            if (gap > .6 || (index > 0 && notes[index - 1].direction != note.direction)) { burst = 0; phrase++; }
            const int anchor = note.direction < 0 ? 1 : 0;
            int lane = anchor;
            if (gap > 0.0 && gap <= .18) lane = (anchor + (++burst / 2)) % 2;
            else burst = 0;
            if (style == 1) lane = (int)(index % 2);
            if (style == 2) lane = phrase % 2;
            if (style == 3) lane = (int)((index / 2) % 2);
            if (style == 4) lane = (int)((index / 3 + index % 3 / 2) % 2);
            if (style == 5) lane = (int)((index / 4 + index % 4 % 2 + anchor) % 2);
            if (holdUntil[lane] > note.time + .0001 && holdUntil[1 - lane] <= note.time + .0001) lane = 1 - lane;
            note.lane = lane;
            note.kind = note.hold > 0.f ? 1 : (note.taps > 1 ? 2 : (note.turn >= 4.5f ? 3 : 0));
            note.startTime = note.time;
            note.movement = 0;
            if (style == 4 && index % 3 == 2) note.movement = lane ? 1 : 2;
            if (style == 5) note.movement = index % 4 == 1 ? 1 : (index % 4 == 3 ? 2 : 0);
            holdUntil[lane] = std::max(holdUntil[lane], note.time + note.hold);
        }
    }

    static const char* LaneLabel(bool air)
    {
        static const int ids[2] = {
            I18N::Register("地面", "地面", "Ground", "地上", "Земля"),
            I18N::Register("空中", "空中", "Air", "空中", "Воздух")
        };
        return I18N::Tr(ids[air ? 1 : 0]);
    }

    static void Enemy(ImDrawList* draw, ImVec2 center, float radius, bool air, bool heavy, ImU32 color)
    {
        const ImU32 ink = IM_COL32(45, 44, 65, 255);
        if (air)
        {
            draw->AddTriangleFilled(ImVec2(center.x - radius * .65f, center.y),
                ImVec2(center.x - radius * 1.85f, center.y - radius * .8f), ImVec2(center.x - radius * 1.2f, center.y + radius * .4f), color);
            draw->AddTriangleFilled(ImVec2(center.x + radius * .65f, center.y),
                ImVec2(center.x + radius * 1.85f, center.y - radius * .8f), ImVec2(center.x + radius * 1.2f, center.y + radius * .4f), color);
        }
        draw->AddCircleFilled(center, radius + 2.f, ink, 32);
        draw->AddCircleFilled(center, radius, color, 32);
        if (heavy) draw->AddCircle(center, radius * .81f, IM_COL32(255, 232, 162, 255), 32, 3.f);
        draw->AddTriangleFilled(ImVec2(center.x - radius * .75f, center.y - radius * .52f),
            ImVec2(center.x - radius * .6f, center.y - radius * 1.4f), ImVec2(center.x - radius * .1f, center.y - radius * .75f), color);
        draw->AddTriangleFilled(ImVec2(center.x + radius * .75f, center.y - radius * .52f),
            ImVec2(center.x + radius * .6f, center.y - radius * 1.4f), ImVec2(center.x + radius * .1f, center.y - radius * .75f), color);
        draw->AddRectFilled(ImVec2(center.x - radius * .53f, center.y - radius * .22f),
            ImVec2(center.x + radius * .53f, center.y + radius * .30f), ink, radius * .16f);
        for (int side : {-1, 1}) draw->AddCircleFilled(ImVec2(center.x + side * radius * .25f, center.y + radius * .03f), radius * .12f, IM_COL32(255, 245, 226, 255), 16);
    }

    struct MuseExit { int lane, taps, kind; double started; };
    struct MuseMotion
    {
        int total = -1, margin = -1, deaths = -1, lane = 0, style = -1, attackCount = 0;
        double clock = 0.0, visualTime = 0.0, attackAt = -10.0;
        std::string attack = "run", previous = "run";
        double previousSeconds = 0.0;
        float jump = 0.f;
        std::map<double, uint8_t> visible;
        std::vector<MuseExit> exits;
    };

    static const char* EnemyModel(int lane, int taps)
    {
        return lane == 1 ? (taps > 1 ? "double" : "air") : "ground";
    }

    void DrawMuseDashOverlay(double clock)
    {
        NativeScene scene;
        if (!BeginNativeScene(kModeMuseDash, clock, scene)) { MuseInput::Reset(); return; }
        ImDrawList* draw = scene.draw;
        const UiKit::Theme& theme = UiKit::Th();
        const float unit = scene.unit, scale = scene.scale;
        const float height = scene.bottom - scene.contentTop;
        const float judgeX = scene.left + (scene.right - scene.left) * .20f;
        const float laneY[2] = { scene.contentTop + height * .72f, scene.contentTop + height * .30f };
        const float radius = 19.f * unit * scale;
        const float modelScale = (laneY[0] - laneY[1]) / 419.7f;
        const float travel = (scene.right - judgeX - 30.f * unit) / (float)scene.preempt;
        const ImU32 colors[2] = { IM_COL32(246, 156, 155, 255), IM_COL32(139, 204, 237, 255) };
        draw->AddRectFilledMultiColor(ImVec2(scene.left, scene.contentTop), ImVec2(scene.right, scene.bottom),
            UiKit::Mix(theme.cardBg, IM_COL32(80, 79, 113, 255), .55f),
            UiKit::Mix(theme.cardBg, IM_COL32(80, 79, 113, 255), .55f), theme.cardBg, theme.cardBg);
        const float drift = (float)std::fmod(std::max(0.0, clock) * 24.0, 130.0) * unit;
        for (int index = -1; index < 13; index++)
        {
            const float buildingX = scene.left + index * 130.f * unit - drift;
            const float roof = scene.contentTop + height * (.32f + .09f * ((index + 15) % 3));
            draw->AddRectFilled(ImVec2(buildingX, roof), ImVec2(buildingX + 95.f * unit, laneY[0] + radius * 1.3f), UiKit::Mix(theme.cardBg, colors[1], .10f), 4.f * unit);
            draw->AddRectFilled(ImVec2(buildingX + 12.f * unit, roof + 15.f * unit), ImVec2(buildingX + 23.f * unit, roof + 28.f * unit), UiKit::A(colors[0], .15f), unit);
        }
        const float floorY = laneY[0] + 207.6f * modelScale;
        draw->AddRectFilled(ImVec2(scene.left, floorY), ImVec2(scene.right, scene.bottom), UiKit::Mix(theme.cardBg, colors[0], .14f));
        draw->AddLine(ImVec2(scene.left, floorY), ImVec2(scene.right, floorY), UiKit::A(colors[0], .55f), 3.f * unit);
        for (int lane = 0; lane < 2; lane++)
        {
            draw->AddLine(ImVec2(judgeX, laneY[lane]), ImVec2(scene.right - 16.f * unit, laneY[lane]), UiKit::A(colors[lane], .27f), 2.f * unit);
            draw->AddCircle(ImVec2(judgeX, laneY[lane]), radius * 1.6f, UiKit::A(colors[lane], .75f), 40, 2.5f * unit);
            draw->AddText(ImGui::GetFont(), 13.f * unit, ImVec2(scene.left + 15.f * unit, laneY[lane] - 6.f * unit), colors[lane], LaneLabel(lane == 1));
        }
        static std::vector<NativeVisualNote> notes(4096);
        const int count = NativeVisualNotes(notes.data(), (int)notes.size(), clock - scene.preempt, clock + scene.preempt);
        const NativeFeedback feedback = NativeHitFeedback(kModeMuseDash, scene.status);
        static MuseMotion motion;
        const int style = ModeSettingGet(kModeMuseDash, 3);
        if (motion.total < 0 || scene.status.hitTotal < motion.total || scene.status.deaths != motion.deaths ||
            clock < motion.clock - .1 || motion.style != style)
        {
            motion = {};
            motion.total = scene.status.hitTotal;
            motion.margin = scene.status.lastHitMargin;
        }
        motion.style = style;
        motion.clock = clock;
        motion.deaths = scene.status.deaths;
        if (!scene.status.paused) motion.visualTime += std::min(.05f, ImGui::GetIO().DeltaTime);
        auto presses = MuseInput::Poll(!scene.status.paused);
        bool ground = false, air = false;
        for (const auto& press : presses) { ground |= press.ground; air |= press.air; }
        if (ground || air)
        {
            const double previousAge = motion.visualTime - motion.attackAt;
            const float previousDuration = MuseSkin::Duration("amiya", motion.attack.c_str());
            const bool previousActive = previousAge < previousDuration;
            motion.previous = previousActive ? motion.attack : "run";
            motion.previousSeconds = previousActive ? previousAge : motion.visualTime;
            motion.attackAt = motion.visualTime;
            motion.attackCount++;
            motion.lane = air && !ground ? 1 : 0;
            if (ground && air) motion.attack = "double_hit_" + std::to_string(1 + motion.attackCount % 2);
            else
            {
                const char* prefix = air ? "air_hit_perfect_" : "road_hit_perfect_";
                motion.attack = std::string(prefix) + std::to_string(1 + motion.attackCount % 4);
            }
        }
        motion.total = scene.status.hitTotal;
        motion.margin = scene.status.lastHitMargin;
        std::map<double, uint8_t> visible;
        for (int index = count - 1; index >= 0; index--)
        {
            const NativeVisualNote& note = notes[index];
            const double dt = note.time - clock;
            const int lane = std::clamp(note.lane, 0, 1);
            visible[note.sourceTime] = note.state;
            const auto previous = motion.visible.find(note.sourceTime);
            if (note.state && previous != motion.visible.end() && previous->second == 0 && feedback.age < .15 && feedback.kind >= 0 && feedback.kind < 2 && motion.exits.size() < 128)
                motion.exits.push_back({lane, note.taps, feedback.kind, motion.visualTime});
            if ((note.state && dt + note.hold < 0.0) || dt + note.hold < -scene.preempt) continue;
            const float enemyX = judgeX + (float)dt * travel;
            if (note.hold > 0.f)
            {
                const float start = std::max(judgeX, enemyX), end = enemyX + note.hold * travel;
                if (end > start)
                {
                    draw->AddRectFilled(ImVec2(start, laneY[lane] - radius * .35f), ImVec2(end, laneY[lane] + radius * .35f), UiKit::A(colors[lane], .3f), radius * .35f);
                    draw->AddLine(ImVec2(start, laneY[lane]), ImVec2(end, laneY[lane]), colors[lane], 3.f * unit);
                    const int beads = std::min(64, std::max(1, (int)((end - start) / (25.f * unit))));
                    for (int bead = 1; bead <= beads; bead++)
                        draw->AddCircleFilled(ImVec2(start + (end - start) * bead / beads, laneY[lane]), 4.f * unit, colors[lane], 12);
                }
            }
            if (note.state) continue;
            const char* entry = note.movement == 1 ? "in_up_23" : (note.movement == 2 ? "in_down_23" : "in_nor_33");
            const char* model = EnemyModel(lane, note.taps);
            const double hitFrame = note.movement == 0 ? .8 : .48;
            const double seconds = dt >= 0.0 ? hitFrame * std::clamp(1.0 - dt / scene.preempt, 0.0, 1.0) : hitFrame - dt;
            if (!MuseSkin::Draw(draw, model, entry, seconds, ImVec2(enemyX, floorY), modelScale))
                Enemy(draw, ImVec2(enemyX, laneY[lane]), radius, lane == 1, note.kind >= 2, colors[lane]);
            if (note.taps > 1)
                MuseSkin::Draw(draw, lane == 0 ? "double" : "ground", entry, seconds, ImVec2(enemyX, floorY), modelScale);
            DrawNativeTapCount(draw, ImVec2(enemyX, laneY[lane] - radius * 2.1f), note.taps, unit);
            if (note.hold > 0.f) draw->AddText(ImVec2(enemyX - radius, laneY[lane] + radius * 1.4f), colors[lane], NativeHoldLabel());
        }
        motion.visible = std::move(visible);
        motion.exits.erase(std::remove_if(motion.exits.begin(), motion.exits.end(), [&](const MuseExit& effect) {
            return motion.visualTime - effect.started > .67;
        }), motion.exits.end());
        for (const MuseExit& effect : motion.exits)
        {
            const double age = motion.visualTime - effect.started;
            const ImVec2 origin(judgeX + (float)age * 90.f * unit, floorY);
            const char* clip = effect.kind == 0 ? "out_p" : "out_g";
            MuseSkin::Draw(draw, EnemyModel(effect.lane, effect.taps), clip, age, origin, modelScale, false, (float)std::clamp((.67 - age) / .16, 0.0, 1.0));
            if (effect.taps > 1) MuseSkin::Draw(draw, effect.lane == 0 ? "double" : "ground", clip, age, origin, modelScale,
                false, (float)std::clamp((.67 - age) / .16, 0.0, 1.0));
        }
        const double attackAge = motion.visualTime - motion.attackAt;
        const float duration = MuseSkin::Duration("amiya", motion.attack.c_str());
        const bool attacking = duration > 0.f && attackAge < duration;
        const char* animation = attacking ? motion.attack.c_str() : "run";
        const double animationTime = attacking ? attackAge : motion.visualTime;
        float jump = 0.f;
        if (motion.lane == 1 && motion.attack.rfind("air_hit_", 0) == 0 && attacking)
        {
            const float rise = (float)std::clamp(attackAge / .055, 0.0, 1.0);
            const float fall = (float)std::clamp((duration - attackAge) / .20, 0.0, 1.0);
            jump = (rise * rise * (3.f - 2.f * rise)) * (fall * fall * (3.f - 2.f * fall));
        }
        if (!scene.status.paused)
        {
            const float rate = (float)(1.0 - std::exp(-ImGui::GetIO().DeltaTime * 65.0));
            motion.jump += (jump - motion.jump) * rate;
        }
        const ImVec2 runner(judgeX - 100.f * modelScale, floorY - (laneY[0] - laneY[1]) * motion.jump);
        const float blend = (float)std::clamp((attacking ? attackAge : attackAge - duration) / .045, 0.0, 1.0);
        if (!MuseSkin::Draw(draw, "amiya", animation, animationTime, runner, modelScale, !attacking, 1.f,
            attacking ? motion.previous.c_str() : motion.attack.c_str(), attacking ? motion.previousSeconds + attackAge : duration, blend))
        {
            draw->AddCircleFilled(ImVec2(runner.x, laneY[0]), radius, colors[0], 32);
            draw->AddText(ImVec2(scene.left + 16.f * unit, scene.contentTop + 10.f * unit), theme.warn, MuseSkin::StatusText());
        }
        DrawNativeFeedback(scene, feedback, ImVec2(judgeX, laneY[motion.lane]), radius);
        EndNativeScene(scene, MuseDashHint());
    }
}
