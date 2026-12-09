#pragma once
// ============================================================
// EditorDisplay.h — 关卡编辑器显示优化
//
// 逆向依据（Assembly-CSharp.dll）：
//   · ADOFAI.LevelEditor.Controls.PropertyControl_DecorationsList.LateUpdate()
//     每帧刷新装饰列表；基类 PropertyControl_List.shownItems 是当前可见行。
//   · ADOFAI.ListItem 的 rt / sourceLevelEvent 指向行矩形与源事件。
//   · ADOFAI.LevelEvent 的 data["maskingType"] 是 MaskingType 装箱枚举：
//       None=0, Mask=1, VisibleInsideMask=2, VisibleOutsideMask=3
//   · scrDecoration.Setup() 对 AddDecoration / AddParticle 都读取该字段，
//     因此标记不能只限 AddDecoration。
//
// 线程模型：
//   · 钩子、Mono 调用、行矩形采集只在游戏托管主线程执行；
//   · 渲染线程只读取线程安全快照并画 ImGui 覆盖层。
// ============================================================

namespace EditorDisplay
{
    bool Enabled();                       // 任意线程
    void SetEnabled(bool enabled);        // 用户开关（写入配置）
    bool HookActive();                    // 任意线程：LateUpdate 钩子已安装

    // 仅游戏托管主线程调用：安装 / 摘钩 / 幂等
    void TickHookOnMainThread();
    bool HookSettled();                   // 任意线程：已安装或确认不可用
    bool HookDetachRequested();            // 任意线程：卸载流程已请求摘钩
    void RequestHookDetach();             // 任意线程：卸载流程
    bool HookDetached();                  // 任意线程：已摘除 / 从未安装

    // 渲染线程：在 ImGui::NewFrame() 之后、Menu::Draw() 之前调用
    void DrawOverlay();

    // 图例与覆盖层共用的颜色（ImGui IM_COL32）
    unsigned MaskColor(int maskingType);
}
