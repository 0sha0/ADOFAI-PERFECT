#include "ChartNative.h"
#include "Lang.h"
#include "UiKit.h"
#include <cmath>

namespace Chart4K
{
    const char* DancingLineTitle()
    {
        static const int id = I18N::Register("跳舞的线", "跳舞的線", "Dancing Line", "ダンシングライン", "Dancing Line");
        return I18N::Tr(id);
    }
    const char* DancingLineDescription()
    {
        static const int id = I18N::Register(
            "跟随音乐沿立体路径前进，每个转角对应冰与火的一次击打。节奏间隔决定路段长度，长按显示延长轨，多押显示次数。",
            "跟隨音樂沿立體路徑前進，每個轉角對應冰與火的一次擊打。節奏間隔決定路段長度，長按顯示延長軌，多押顯示次數。",
            "Follow the music along a raised path. Each corner marks an ADOFAI hit. Rhythm intervals set segment lengths; rails show holds and badges show multiple taps.",
            "音楽に合わせて立体の道を進み、曲がり角で ADOFAI の打撃を行います。拍の間隔が道の長さになり、長押しはレール、連打は回数で表示します。",
            "Двигайтесь под музыку по объёмной дорожке. Каждый угол — удар ADOFAI. Интервалы задают длину участков, рельсы обозначают удержания, значки — число нажатий.");
        return I18N::Tr(id);
    }
    const char* DancingLineHint()
    {
        static const int id = I18N::Register("到转角按键 · 冰与火原生判定", "到轉角按鍵 · 冰與火原生判定",
            "Tap at corners · ADOFAI judges every hit", "曲がり角で入力 · 判定は ADOFAI", "Нажимайте на поворотах · оценка ADOFAI");
        return I18N::Tr(id);
    }

    void GenerateDancingLine(std::vector<NativeVisualNote>& notes, int style)
    {
        ImVec2 position(0.f, 0.f);
        const ImVec2 directions[4] = { ImVec2(1, 0), ImVec2(0, 1), ImVec2(-1, 0), ImVec2(0, -1) };
        style = std::clamp(style, 0, 5);
        float elevation = 0.f;
        for (size_t index = 0; index < notes.size(); index++)
        {
            NativeVisualNote& note = notes[index];
            note.startTime = index > 0 ? notes[index - 1].time : note.time - .65;
            note.from = position;
            const float distance = (float)(std::max(0.0, note.time - note.startTime) * 4.0);
            int heading = (int)(index % 2);
            if (style == 1) heading = 1 - heading;
            if (style == 2) heading = index % 2 ? 1 : (index / 2 % 2 ? 2 : 0);
            if (style == 3) heading = (int)(index % 4);
            if (style == 4) heading = index % 2 ? (index / 2 % 4 < 2 ? 1 : 3) : 0;
            if (style == 5) heading = index % 2 ? 1 : (note.direction < 0 ? 2 : 0);
            const ImVec2 direction = directions[heading];
            position.x += direction.x * distance;
            position.y += direction.y * distance;
            note.position = position;
            note.fromHeight = elevation;
            elevation += style == 3 ? distance * .40f : (style == 4 ? distance * .14f : 0.f);
            note.height = elevation;
            note.holdEnd = position;
            note.lane = heading % 2;
            note.kind = note.hold > 0.f ? 1 : (note.taps > 1 ? 2 : 0);
        }
        for (size_t index = 0; index < notes.size(); index++)
        {
            NativeVisualNote& note = notes[index];
            const NativeVisualNote& segment = index + 1 < notes.size() ? notes[index + 1] : note;
            const float dx = segment.position.x - segment.from.x, dy = segment.position.y - segment.from.y;
            const float length = std::sqrt(dx * dx + dy * dy);
            if (length > .00001f)
                note.holdEnd = ImVec2(note.position.x + dx / length * note.hold * 4.f, note.position.y + dy / length * note.hold * 4.f);
        }
    }

    static void Prism(ImDrawList* draw, ImVec2 center, float radius, float height, ImU32 face)
    {
        const ImVec2 top[4] = { ImVec2(center.x, center.y - radius * .55f - height),
            ImVec2(center.x + radius, center.y - height), ImVec2(center.x, center.y + radius * .55f - height),
            ImVec2(center.x - radius, center.y - height) };
        const ImVec2 left[4] = { top[3], top[2], ImVec2(top[2].x, top[2].y + height), ImVec2(top[3].x, top[3].y + height) };
        const ImVec2 right[4] = { top[2], top[1], ImVec2(top[1].x, top[1].y + height), ImVec2(top[2].x, top[2].y + height) };
        draw->AddConvexPolyFilled(left, 4, UiKit::Mix(face, IM_COL32(12, 38, 48, 255), .34f));
        draw->AddConvexPolyFilled(right, 4, UiKit::Mix(face, IM_COL32(12, 38, 48, 255), .57f));
        draw->AddConvexPolyFilled(top, 4, face);
        draw->AddPolyline(top, 4, UiKit::A(IM_COL32_WHITE, .45f), ImDrawFlags_Closed, 1.f);
    }

    void DrawDancingLineOverlay(double clock)
    {
        NativeScene scene;
        if (!BeginNativeScene(kModeDancingLine, clock, scene)) return;
        ImDrawList* draw = scene.draw;
        const UiKit::Theme& theme = UiKit::Th();
        const float unit = scene.unit;
        const float sceneHeight = scene.bottom - scene.contentTop;
        const ImU32 teal = IM_COL32(111, 217, 201, 255);
        const ImU32 ivory = IM_COL32(220, 235, 229, 255);
        const ImU32 gold = IM_COL32(246, 196, 112, 255);
        draw->AddRectFilledMultiColor(ImVec2(scene.left, scene.contentTop), ImVec2(scene.right, scene.bottom),
            UiKit::Mix(theme.cardBg, IM_COL32(35, 81, 89, 255), .6f),
            UiKit::Mix(theme.cardBg, IM_COL32(35, 81, 89, 255), .6f), theme.cardBg, theme.cardBg);
        for (int index = 0; index < 7; index++)
        {
            const float peakX = scene.left + (scene.right - scene.left) * index / 6.f;
            const float peak = scene.contentTop + sceneHeight * (.14f + .07f * (index % 3));
            draw->AddTriangleFilled(ImVec2(peakX - 140.f * unit, scene.contentTop + sceneHeight * .58f),
                ImVec2(peakX, peak), ImVec2(peakX + 170.f * unit, scene.contentTop + sceneHeight * .58f),
                UiKit::Mix(theme.cardBg, teal, index % 2 ? .09f : .14f));
        }
        static std::vector<NativeVisualNote> notes(4096);
        const int count = NativeVisualNotes(notes.data(), (int)notes.size(), clock - scene.preempt, clock + scene.preempt * 1.6);
        ImVec2 head;
        float headHeight = 0.f;
        int target = -1;
        for (int index = 0; index < count; index++)
        {
            if (notes[index].state == 0) { target = index; break; }
        }
        if (target >= 0)
        {
            const NativeVisualNote& note = notes[target];
            const double duration = std::max(.000001, note.time - note.startTime);
            const float progress = (float)std::clamp((clock - note.startTime) / duration, 0.0, 1.0);
            head = ImVec2(note.from.x + (note.position.x - note.from.x) * progress,
                note.from.y + (note.position.y - note.from.y) * progress);
            headHeight = note.fromHeight + (note.height - note.fromHeight) * progress;
        }
        else if (count > 0) { head = notes[count - 1].position; headHeight = notes[count - 1].height; }
        const float pixels = sceneHeight * .70f / (float)(scene.preempt * 4.0);
        const ImVec2 anchor((scene.left + scene.right) * .5f, scene.contentTop + sceneHeight * .78f);
        const auto project = [&](ImVec2 world, float elevation) {
            const float horizontal = world.x - head.x, vertical = world.y - head.y;
            return ImVec2(anchor.x + (horizontal - vertical) * pixels * 1.5f,
                anchor.y - (horizontal + vertical) * pixels * .50f - (elevation - headHeight) * pixels);
        };
        const float half = 8.f * unit * scene.scale;
        for (int index = count - 1; index >= 0; index--)
        {
            const NativeVisualNote& note = notes[index];
            const ImVec2 start = project(note.from, note.fromHeight), end = project(note.position, note.height);
            const float dx = end.x - start.x, dy = end.y - start.y;
            const float length = std::sqrt(dx * dx + dy * dy);
            if (length < .01f) continue;
            const ImVec2 normal(-dy / length * half, dx / length * half);
            const ImVec2 face[4] = { ImVec2(start.x + normal.x, start.y + normal.y), ImVec2(end.x + normal.x, end.y + normal.y),
                ImVec2(end.x - normal.x, end.y - normal.y), ImVec2(start.x - normal.x, start.y - normal.y) };
            ImVec2 shadow[4];
            for (int vertex = 0; vertex < 4; vertex++) shadow[vertex] = ImVec2(face[vertex].x, face[vertex].y + 9.f * unit);
            draw->AddConvexPolyFilled(shadow, 4, UiKit::Mix(theme.cardBg, teal, .24f));
            draw->AddConvexPolyFilled(face, 4, note.state ? UiKit::Mix(ivory, teal, .65f) : ivory);
            draw->AddLine(start, end, UiKit::A(note.state ? teal : theme.cardBg, .28f), 2.f * unit);
            if (note.hold > 0.f)
            {
                const ImVec2 holdEnd = project(note.holdEnd, note.height);
                const float holdDx = holdEnd.x - end.x, holdDy = holdEnd.y - end.y;
                const float holdLength = std::max(.01f, std::sqrt(holdDx * holdDx + holdDy * holdDy));
                const ImVec2 rail(-holdDy / holdLength * half, holdDx / holdLength * half);
                draw->AddLine(ImVec2(end.x + rail.x, end.y + rail.y - 5.f * unit),
                    ImVec2(holdEnd.x + rail.x, holdEnd.y + rail.y - 5.f * unit), gold, 3.f * unit);
                draw->AddLine(ImVec2(end.x - rail.x, end.y - rail.y - 5.f * unit),
                    ImVec2(holdEnd.x - rail.x, holdEnd.y - rail.y - 5.f * unit), gold, 3.f * unit);
            }
            Prism(draw, end, half * 1.35f, 3.f * unit, note.state ? teal : gold);
            if (index == target)
            {
                draw->AddCircle(end, 22.f * unit * scene.scale, UiKit::A(gold, .8f), 40, 2.4f * unit);
                if (note.hold > 0.f) draw->AddText(ImVec2(end.x + 20.f * unit, end.y - 20.f * unit), gold, NativeHoldLabel());
            }
            DrawNativeTapCount(draw, ImVec2(end.x, end.y - 33.f * unit), note.taps, unit);
        }
        const NativeFeedback feedback = NativeHitFeedback(kModeDancingLine, scene.status);
        if (target >= 0) draw->AddLine(project(notes[target].from, notes[target].fromHeight), anchor, teal, 5.f * unit);
        draw->AddCircleFilled(ImVec2(anchor.x, anchor.y + 4.f * unit), 21.f * unit * scene.scale, UiKit::A(theme.winBg, .3f), 32);
        Prism(draw, anchor, 15.f * unit * scene.scale, 24.f * unit * scene.scale,
            feedback.age < .15 && GlobalSettingGet(28) ? feedback.color : teal);
        DrawNativeFeedback(scene, feedback, ImVec2(anchor.x, anchor.y - 20.f * unit), 17.f * unit);
        EndNativeScene(scene, DancingLineHint());
    }
}
