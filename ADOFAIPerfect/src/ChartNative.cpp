#include "ChartNative.h"
#include "RenderHook.h"
#include "GameBridge.h"
#include "Lang.h"
#include "StreamMode.h"
#include "UiKit.h"
#include "imgui_internal.h"
#include "MuseSkin.h"
#include "MuseInput.h"
#include <cmath>
#include <cstdio>
#include <cfloat>

namespace Chart4K
{
    void BuildNativeReadNotes(const RawFloor* floors, int count, bool songUnits, std::vector<NativeVisualNote>& out)
    {
        out.clear();
        if (!floors || count <= 1) return;
        out.reserve((size_t)count - 1);
        for (int index = 1; index < count; index++)
        {
            const RawFloor& floor = floors[index];
            if (!floor.valid || floor.midSpin || floor.fake || floor.autoPlay) continue;
            NativeVisualNote note;
            note.time = songUnits ? floor.t : floor.tp;
            note.sourceTime = note.time;
            note.turn = (float)floor.ang;
            note.direction = floor.ccw ? -1 : 1;
            note.taps = std::max(1, floor.taps);
            if (floor.holdLen >= 0 && index + 1 < count)
            {
                const double end = songUnits ? floors[index + 1].t : floors[index + 1].tp;
                note.hold = (float)std::max(0.0, end - note.time);
            }
            out.push_back(note);
        }
    }

    enum NativeText { Display, Speed, Offset, Scale, Dim, Feedback, InputHint, Combo, Accuracy, Hold, TextCount };

    static const char* Text(NativeText key)
    {
        static const int ids[TextCount] = {
            I18N::Register("画面设置", "畫面設定", "Scene settings", "画面設定", "Настройки сцены"),
            I18N::Register("滚动速度", "捲動速度", "Scroll speed", "スクロール速度", "Скорость прокрутки"),
            I18N::Register("显示偏移", "顯示偏移", "Display offset", "表示オフセット", "Смещение отображения"),
            I18N::Register("场景尺寸", "場景尺寸", "Scene size", "シーンの大きさ", "Размер сцены"),
            I18N::Register("背景压暗", "背景壓暗", "Background dim", "背景の暗さ", "Затемнение фона"),
            I18N::Register("击打反馈", "擊打回饋", "Hit feedback", "打撃フィードバック", "Отклик ударов"),
            I18N::Register("按冰与火允许的任意键打击。转弯、上下层仅用于读谱；长按、多押、失误和成绩全部遵循冰与火规则。此模式不代打，也不改变判定窗口。",
                "按冰與火允許的任意鍵打擊。轉彎、上下層僅用於讀譜；長按、多押、失誤與成績全部遵循冰與火規則。此模式不代打，也不改變判定視窗。",
                "Use any hit key accepted by ADOFAI. Turns and upper/lower lanes are reading cues. Holds, multiple taps, misses and scores follow ADOFAI rules. This mode never plays for you or changes hit windows.",
                "ADOFAI が受け付ける任意のキーで叩きます。曲がり角と上下レーンは読譜の目印です。長押し・連打・ミス・成績は ADOFAI のルールに従い、代打や判定幅の変更は行いません。",
                "Используйте любую клавишу удара ADOFAI. Повороты и два уровня помогают читать ритм. Удержания, несколько нажатий, промахи и оценки определяет ADOFAI. Режим не играет за вас и не меняет окна попадания."),
            I18N::Register("连击", "連擊", "Combo", "コンボ", "Комбо"),
            I18N::Register("准确率", "準確率", "Accuracy", "精度", "Точность"),
            I18N::Register("长按", "長按", "Hold", "長押し", "Удержание")
        };
        return I18N::Tr(ids[key]);
    }

    const char* NativeHoldLabel() { return Text(Hold); }

    const char* NativeStyleName(int mode, int style)
    {
        static const int line[6] = {
            I18N::Register("经典阶梯", "經典階梯", "Classic stairs", "基本階段", "Классическая лестница"),
            I18N::Register("镜像阶梯", "鏡像階梯", "Mirror stairs", "反転階段", "Зеркальная лестница"),
            I18N::Register("蛇形折返", "蛇形折返", "Switchbacks", "蛇行折り返し", "Серпантин"),
            I18N::Register("立体螺旋", "立體螺旋", "Rising spiral", "立体らせん", "Восходящая спираль"),
            I18N::Register("摆动桥梁", "擺動橋樑", "Swinging bridges", "揺れる橋", "Качающиеся мосты"),
            I18N::Register("冰火转向", "冰火轉向", "ADOFAI turns", "ADOFAI の旋回", "Повороты ADOFAI")
        };
        static const int muse[6] = {
            I18N::Register("经典音组", "經典音組", "Classic phrases", "基本フレーズ", "Классические фразы"),
            I18N::Register("上下交互", "上下交互", "Alternating", "上下交互", "Чередование"),
            I18N::Register("同层纵连", "同層縱連", "Same-lane jacks", "同レーン連打", "Повторы на уровне"),
            I18N::Register("双音切换", "雙音切換", "Paired streams", "2音切り替え", "Парные потоки"),
            I18N::Register("切分混插", "切分混插", "Syncopation", "シンコペーション", "Синкопа"),
            I18N::Register("技术升降", "技術升降", "Technical arcs", "テクニカル上下", "Технические дуги")
        };
        return I18N::Tr((mode == kModeDancingLine ? line : muse)[std::clamp(style, 0, 5)]);
    }

    const char* NativeStyleHint(int mode, int style)
    {
        static const int line[6] = {
            I18N::Register("沿两条正交方向交替延伸；路段长短保持原曲节奏。", "沿兩條正交方向交替延伸；路段長短保持原曲節奏。", "Alternate two perpendicular directions; segment lengths preserve the rhythm.", "直交する2方向を交互に進み、道の長さでリズムを示します。", "Чередование двух перпендикулярных направлений с сохранением ритма."),
            I18N::Register("左右镜像经典阶梯，改变转角的视觉方向。", "左右鏡像經典階梯，改變轉角的視覺方向。", "Mirror the stairs to reverse the visual reading direction.", "階段を左右反転し、曲がり角の見え方を変えます。", "Зеркальная лестница меняет направление чтения поворотов."),
            I18N::Register("左右来回折返，并沿纵向前进；适合密集交互段。", "左右來回折返，並沿縱向前進；適合密集交互段。", "Turn left and right while advancing; useful for dense alternating phrases.", "左右に折り返しながら前進。密集した交互フレーズ向け。", "Повороты влево и вправо при движении вперёд для плотных фраз."),
            I18N::Register("连续同向直角转弯，逐段升高，分开交叠路径。", "連續同向直角轉彎，逐段升高，分開交疊路徑。", "Keep turning in one direction and rise to separate crossing paths.", "同じ向きに直角旋回し、高さを増して交差する道を分離します。", "Повороты в одну сторону с подъёмом разделяют пересечения."),
            I18N::Register("横向桥梁连接上下摆动的路径，保留每个原生转角。", "橫向橋樑連接上下擺動的路徑，保留每個原生轉角。", "Bridges connect swinging paths while retaining every native hit.", "上下に揺れる道を橋で結び、すべての打撃を残します。", "Мосты соединяют качающиеся пути с сохранением всех ударов."),
            I18N::Register("顺时针和逆时针决定横向转角朝向，逐砖跟随原关。", "順時針和逆時針決定橫向轉角朝向，逐磚跟隨原關。", "Clockwise and counterclockwise changes choose the lateral direction.", "原曲の時計回り・反時計回りで横方向を選びます。", "Вращение ADOFAI определяет боковое направление поворотов.")
        };
        static const int muse[6] = {
            I18N::Register("转向定层，密集音组每两音换层；长按优先避让。", "轉向定層，密集音組每兩音換層；長按優先避讓。", "Direction chooses lanes; dense phrases switch every two hits and avoid holds.", "方向でレーンを選び、密集音は2音ごとに切り替え、長押しを避けます。", "Направление задаёт уровень, плотные фразы меняются каждые два удара."),
            I18N::Register("逐音上下交替，形成连续交互；不会增减原生击打。", "逐音上下交替，形成連續交互；不會增減原生擊打。", "Alternate air and ground on every hit without changing native inputs.", "すべての音で上下交互。原生入力数は変わりません。", "Чередование воздуха и земли без изменения числа ударов."),
            I18N::Register("一个音组集中在同层纵连，停顿或转向后换层。", "一個音組集中在同層縱連，停頓或轉向後換層。", "Keep each phrase on one lane; switch after a rest or direction change.", "同フレーズを同レーンで連打し、休符や方向変更で切り替えます。", "Повторы фразы на одном уровне, смена после паузы или поворота."),
            I18N::Register("地地、空空循环；真正多押使用专用双押外观与次数提示。", "地地、空空循環；真正多押使用專用雙押外觀與次數提示。", "Cycle ground-ground and air-air; native multitaps keep their dedicated visual.", "地上2音・空中2音を繰り返し、連打ブロックは専用表示にします。", "Цикл земля-земля, воздух-воздух; мультинажатия имеют отдельный вид."),
            I18N::Register("两音同层后插入另一层，配合升降入场表现切分。", "兩音同層後插入另一層，配合升降入場表現切分。", "Insert opposite-lane hits after a pair, with curved entrances.", "同レーン2音に反対レーンを混ぜ、上下から入場します。", "Два удара на уровне и вставка другого с дуговым входом."),
            I18N::Register("交互、换组、上升与下落混合，落点严格保持原生时间。", "交互、換組、上升與下落混合，落點嚴格保持原生時間。", "Mix alternation, phrase changes and rising/falling entrances at native times.", "交互・フレーズ変更・上昇下降を混ぜ、原曲の時刻を保ちます。", "Чередование, смена фраз и дуговой вход сохраняют время ADOFAI.")
        };
        return I18N::Tr((mode == kModeDancingLine ? line : muse)[std::clamp(style, 0, 5)]);
    }

    void DrawNativeSettingsPage(int mode)
    {
        if (mode != kModeDancingLine && mode != kModeMuseDash) return;
        const bool line = mode == kModeDancingLine;
        ImGui::PushID(mode);
        BeginCard4K("##native_main", 0.f);
        bool enabled = ModeSettingGet(mode, 0) != 0;
        if (TitleToggleRow("##native_enable", 19.f, line ? DancingLineTitle() : MuseDashTitle(), &enabled))
            ModeSettingSet(mode, 0, enabled);
        UiKit::CardHint(line ? DancingLineDescription() : MuseDashDescription());
        EndCard4K();
        UiKit::Space();

        BeginCard4K("##native_patterns", 0.f);
        static const int patternLabel = I18N::Register("生成手法", "生成手法", "Chart pattern", "譜面パターン", "Рисунок карты");
        int style = ModeSettingGet(mode, 3);
        const char* names[6];
        for (int index = 0; index < 6; index++) names[index] = NativeStyleName(mode, index);
        if (UiKit::ComboRow("##native_pattern", I18N::Tr(patternLabel), &style, names, 6)) ModeSettingSet(mode, 3, style);
        UiKit::CardHint(NativeStyleHint(mode, style));
        EndCard4K();
        UiKit::Space();
        if (!line)
        {
            MuseInput::DrawSettings();
            UiKit::Space();
        }

        BeginCard4K("##native_display", 0.f);
        UiKit::CardTitle(Text(Display), nullptr);
        int speed = ModeSettingGet(mode, 1);
        if (UiKit::SliderIntRow("##native_speed", Text(Speed), &speed, 1, 12)) ModeSettingSet(mode, 1, speed);
        int offset = ModeSettingGet(mode, 2);
        if (UiKit::SliderIntRow("##native_offset", Text(Offset), &offset, -300, 300, "%d ms")) ModeSettingSet(mode, 2, offset);
        int scale = NativeScaleGet(mode);
        if (UiKit::SliderIntRow("##native_scale", Text(Scale), &scale, 70, 140, "%d%%")) NativeScaleSet(mode, scale);
        int dim = NativeDimGet(mode);
        if (UiKit::SliderIntRow("##native_dim", Text(Dim), &dim, 0, 100, "%d%%")) NativeDimSet(mode, dim);
        ImGui::Dummy(ImVec2(0, 0));
        EndCard4K();
        UiKit::Space();

        BeginCard4K("##native_feedback", 0.f);
        UiKit::CardTitle(Text(Feedback), nullptr);
        bool effects = GlobalSettingGet(28) != 0;
        if (UiKit::CheckRow("##native_effects", I18N::Tr(I18N::LBL_HITFX), &effects)) GlobalSettingSet(28, effects);
        bool judgement = GlobalSettingGet(29) != 0;
        if (UiKit::CheckRow("##native_judgement", I18N::Tr(I18N::LBL_JUDGE), &judgement)) GlobalSettingSet(29, judgement);
        UiKit::CardHint(Text(InputHint));
        EndCard4K();
        ImGui::PopID();
        if (!line)
        {
            UiKit::Space();
            BeginCard4K("##muse_skin_status", 0.f);
            UiKit::CardHint(MuseSkin::StatusText());
            EndCard4K();
        }
    }

    bool BeginNativeScene(int mode, double clock, NativeScene& scene)
    {
        GameBridge::GetStatusSnapshot(&scene.status);
        const CheatState::Status& status = scene.status;
        if (!status.bridgeReady || !status.controllerAlive || status.state < 0 || status.state >= 5 ||
            (!status.gameworld && (status.state < 1 || status.state > 4))) return false;
        RenderHook_SetCaptureWanted(false);
        RenderHook::GetGameWindowSize(&scene.width, &scene.height);
        if (scene.width < 300.f || scene.height < 240.f) return false;
        scene.unit = std::max(.65f, std::min(scene.width / 1280.f, scene.height / 720.f));
        scene.scale = NativeScaleGet(mode) / 100.f;
        scene.left = scene.width * .045f;
        scene.right = scene.width * .955f;
        scene.top = std::max(65.f * scene.unit, scene.height * .13f);
        scene.bottom = std::min(scene.height * .89f, scene.top + scene.height * .60f * scene.scale);
        scene.contentTop = scene.top + 70.f * scene.unit;
        scene.clock = clock;
        scene.preempt = 4.8 / std::sqrt((double)std::clamp(ModeSettingGet(mode, 1), 1, 12));
        const char* window = mode == kModeDancingLine ? "##dancing_line_overlay" : "##muse_dash_overlay";
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImVec2(scene.width, scene.height));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::Begin(window, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
            ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
            ImGuiWindowFlags_NoBringToFrontOnFocus);
        StreamMode::MarkWindow(window, StreamMode::EL_TRACK);
        ImGui::BringWindowToDisplayBack(ImGui::GetCurrentWindow());
        scene.draw = ImGui::GetWindowDrawList();
        const UiKit::Theme& theme = UiKit::Th();
        scene.draw->AddRectFilled(ImVec2(0, 0), ImVec2(scene.width, scene.height), UiKit::A(theme.winBg, NativeDimGet(mode) / 100.f));
        scene.draw->AddRectFilled(ImVec2(scene.left, scene.top), ImVec2(scene.right, scene.bottom), UiKit::A(theme.cardBg, .96f), 8.f * scene.unit);
        scene.draw->AddRect(ImVec2(scene.left, scene.top), ImVec2(scene.right, scene.bottom), theme.line, 8.f * scene.unit);
        scene.draw->AddRectFilled(ImVec2(scene.left + 18.f * scene.unit, scene.top + 17.f * scene.unit),
            ImVec2(scene.left + 21.f * scene.unit, scene.top + 35.f * scene.unit), theme.accent, scene.unit);
        scene.draw->AddText(ImGui::GetFont(), 20.f * scene.unit, ImVec2(scene.left + 32.f * scene.unit, scene.top + 15.f * scene.unit),
            theme.text, mode == kModeDancingLine ? DancingLineTitle() : MuseDashTitle());
        char hud[160];
        snprintf(hud, sizeof(hud), "%s  %d     %s  %.2f%%", Text(Combo), status.combo, Text(Accuracy),
            status.hitTotal > 0 ? status.percentAcc * 100.f : 100.f);
        const float hudSize = 14.f * scene.unit;
        const float hudWidth = ImGui::GetFont()->CalcTextSizeA(hudSize, FLT_MAX, 0.f, hud).x;
        const float titleWidth = ImGui::GetFont()->CalcTextSizeA(20.f * scene.unit, FLT_MAX, 0.f,
            mode == kModeDancingLine ? DancingLineTitle() : MuseDashTitle()).x;
        const float hudY = titleWidth + hudWidth + 90.f * scene.unit < scene.right - scene.left ? scene.top + 19.f * scene.unit : scene.top + 45.f * scene.unit;
        scene.draw->AddText(ImGui::GetFont(), hudSize, ImVec2(scene.right - hudWidth - 18.f * scene.unit, hudY), theme.textDim, hud);
        scene.draw->PushClipRect(ImVec2(scene.left + scene.unit, scene.contentTop), ImVec2(scene.right - scene.unit, scene.bottom - scene.unit), true);
        return true;
    }

    void EndNativeScene(const NativeScene& scene, const char* hint)
    {
        scene.draw->PopClipRect();
        scene.draw->AddText(ImGui::GetFont(), 13.f * scene.unit,
            ImVec2(scene.left + 16.f * scene.unit, scene.bottom + 12.f * scene.unit), UiKit::Th().textDim,
            hint, nullptr, scene.right - scene.left - 32.f * scene.unit);
        ImGui::End();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();
    }

    NativeFeedback NativeHitFeedback(int mode, const CheatState::Status& status)
    {
        struct Runtime { int total = -1, margin = -1, deaths = -1; double time = -10.0; };
        static Runtime runtime[2];
        Runtime& current = runtime[mode - kModeDancingLine];
        const double wall = ImGui::GetTime();
        if (current.total < 0 || status.hitTotal < current.total || status.deaths != current.deaths)
        {
            current.total = status.hitTotal;
            current.margin = status.lastHitMargin;
            current.time = -10.0;
        }
        else if (status.hitTotal != current.total || status.lastHitMargin != current.margin)
        {
            current.total = status.hitTotal;
            current.margin = status.lastHitMargin;
            current.time = wall;
        }
        current.deaths = status.deaths;
        NativeFeedback feedback;
        feedback.age = status.paused ? 10.0 : wall - current.time;
        const int margin = status.lastHitMargin;
        if (margin < 0) return feedback;
        feedback.kind = ((margin >= 2 && margin <= 4) || margin == 10) ? 0 : (margin == 1 || margin == 5 ? 1 : 2);
        feedback.color = feedback.kind == 0 ? UiKit::Th().good : (feedback.kind == 1 ? UiKit::Th().warn : UiKit::Th().bad);
        return feedback;
    }

    void DrawNativeFeedback(const NativeScene& scene, const NativeFeedback& feedback, ImVec2 position, float radius)
    {
        if (feedback.kind < 0 || feedback.age < 0.0 || feedback.age > .5) return;
        const float fade = (float)(1.0 - feedback.age / .5);
        if (GlobalSettingGet(28))
        {
            scene.draw->AddCircle(position, radius * (1.4f + (float)feedback.age * 4.f), UiKit::A(feedback.color, fade), 40, 3.f * scene.unit * fade);
            for (int index = 0; index < 8; index++)
            {
                const float angle = index * .78539816f;
                const float distance = radius * (1.5f + (float)feedback.age * 6.f);
                const ImVec2 spark(position.x + std::cos(angle) * distance, position.y + std::sin(angle) * distance);
                scene.draw->AddCircleFilled(spark, 3.f * scene.unit * fade, UiKit::A(feedback.color, fade), 12);
            }
        }
        if (GlobalSettingGet(29))
        {
            const char* label = feedback.kind == 0 ? "PERFECT" : (feedback.kind == 1 ? "GOOD" : "MISS");
            const float size = 21.f * scene.unit;
            const float textWidth = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.f, label).x;
            scene.draw->AddText(ImGui::GetFont(), size, ImVec2(position.x - textWidth * .5f, position.y - radius * 3.f - (float)feedback.age * 15.f),
                UiKit::A(feedback.color, fade), label);
        }
    }

    void DrawNativeTapCount(ImDrawList* draw, ImVec2 position, int taps, float unit)
    {
        if (taps <= 1) return;
        char count[24];
        snprintf(count, sizeof(count), "x%d", taps);
        const float size = 14.f * unit;
        const ImVec2 text = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.f, count);
        draw->AddRectFilled(ImVec2(position.x - text.x * .5f - 5.f * unit, position.y - 2.f * unit),
            ImVec2(position.x + text.x * .5f + 5.f * unit, position.y + text.y + 2.f * unit), UiKit::Th().rowBgSel, 4.f * unit);
        draw->AddText(ImGui::GetFont(), size, ImVec2(position.x - text.x * .5f, position.y), UiKit::Th().text, count);
    }
}
