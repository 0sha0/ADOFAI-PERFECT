#include "EditorDisplay.h"
#include "CheatState.h"
#include "Lang.h"
#include "Log.h"
#include "MonoApi.h"

#include <windows.h>
#include <detours/detours.h>

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

#include "imgui.h"

namespace EditorDisplay
{
    using namespace MonoApi;

    namespace
    {
        constexpr const char* kPrefKey = "editor.maskedges";
        constexpr DWORD kSnapshotMaxAgeMs = 1000;
        constexpr int kMaxRows = 128;

        struct Vec2 { float x, y; };
        struct Vec3 { float x, y, z; };

        struct Row
        {
            int   maskingType = 0;
            float left = 0.f, top = 0.f, right = 0.f, bottom = 0.f;
        };

        struct Snapshot
        {
            std::vector<Row> rows;
            float screenW = 0.f;
            float screenH = 0.f;
            DWORD updatedTick = 0;
        };

        struct GameApi
        {
            MonoClass*      clsDecorationsList = nullptr;
            MonoClassField* fShownItems = nullptr;
            MonoClass*      clsListItem = nullptr;
            MonoClassField* fRowRect = nullptr;
            MonoClassField* fSourceEvent = nullptr;
            MonoClass*      clsLevelEvent = nullptr;
            MonoMethod*     mContainsKey = nullptr;
            MonoMethod*     mGetDataItem = nullptr;

            MonoClass*      clsRectTransform = nullptr;
            MonoMethod*     mGetWorldCorners = nullptr;
            MonoClass*      clsRectTransformUtility = nullptr;
            MonoMethod*     mWorldToScreenPoint = nullptr;
            MonoClass*      clsVector3 = nullptr;

            MonoClass*      clsCanvas = nullptr;
            MonoMethod*     mGetWorldCamera = nullptr;
            MonoClass*      clsBehaviour = nullptr;
            MonoMethod*     mGetEnabled = nullptr;

            MonoClass*      clsScnEditor = nullptr;
            MonoClassField* fEditorInstance = nullptr;
            MonoClassField* fLevelEditorCanvas = nullptr;
            MonoVTable*     vtScnEditor = nullptr;

            MonoClass*      clsScreen = nullptr;
            MonoMethod*     mGetScreenWidth = nullptr;
            MonoMethod*     mGetScreenHeight = nullptr;

            MonoClass*      clsList = nullptr;
            MonoMethod*     mListGetCount = nullptr;
            MonoMethod*     mListGetItem = nullptr;
        };

        std::mutex g_cacheMutex;
        Snapshot   g_cache;

        std::atomic<bool> g_enabled{ true };
        std::once_flag    g_enabledOnce;
        std::atomic<bool> g_hookSettled{ false };
        std::atomic<bool> g_hookAttached{ false };
        std::atomic<bool> g_hookDetachRequested{ false };
        std::atomic<bool> g_hookDetached{ true };
        std::atomic<int>  g_attachTries{ 0 };

        GameApi g_api;

        typedef void(__fastcall* LateUpdate_t)(void* self);
        LateUpdate_t g_origLateUpdate = nullptr;
        void*        g_lateUpdateTarget = nullptr;

        void LoadEnabledOnce()
        {
            std::call_once(g_enabledOnce, [] {
                g_enabled.store(I18N::Prefs::GetInt(kPrefKey, 1) != 0,
                                std::memory_order_relaxed);
            });
        }

        void ClearSnapshot()
        {
            std::lock_guard<std::mutex> lock(g_cacheMutex);
            g_cache.rows.clear();
            g_cache.screenW = 0.f;
            g_cache.screenH = 0.f;
            g_cache.updatedTick = GetTickCount();
        }

        void PublishSnapshot(std::vector<Row>& rows, float screenW, float screenH)
        {
            std::lock_guard<std::mutex> lock(g_cacheMutex);
            g_cache.rows.swap(rows);
            g_cache.screenW = screenW;
            g_cache.screenH = screenH;
            g_cache.updatedTick = GetTickCount();
        }

        MonoObject* Invoke(MonoMethod* method, void* obj, void** args)
        {
            if (!method || !mono_runtime_invoke)
                return nullptr;
            MonoObject* exc = nullptr;
            MonoObject* ret = mono_runtime_invoke(method, obj, args, &exc);
            return exc ? nullptr : ret;
        }

        bool InvokeVoid(MonoMethod* method, void* obj, void** args)
        {
            if (!method || !mono_runtime_invoke)
                return false;
            MonoObject* exc = nullptr;
            mono_runtime_invoke(method, obj, args, &exc);
            return exc == nullptr;
        }

        bool UnboxBool(MonoObject* obj)
        {
            return obj && mono_object_unbox && *(bool*)mono_object_unbox(obj);
        }

        int32_t UnboxInt(MonoObject* obj)
        {
            return (obj && mono_object_unbox) ? *(int32_t*)mono_object_unbox(obj) : 0;
        }

        bool ResolveMethodOnClass(MonoClass* klass, const char* name, int argc,
                                  MonoMethod** out)
        {
            *out = klass ? mono_class_get_method_from_name(klass, name, argc) : nullptr;
            return *out != nullptr;
        }

        bool ResolveGameApi()
        {
            if (!MonoApi::Ready() || !mono_image_loaded || !mono_class_from_name ||
                !mono_class_get_field_from_name || !mono_class_get_method_from_name ||
                !mono_field_static_get_value || !mono_field_get_value ||
                !mono_object_get_class || !mono_object_unbox || !mono_array_new ||
                !mono_array_addr_with_size || !mono_class_vtable || !mono_runtime_invoke)
                return false;

            MonoImage* game = mono_image_loaded("Assembly-CSharp");
            MonoImage* core = mono_image_loaded("UnityEngine.CoreModule");
            MonoImage* ui = mono_image_loaded("UnityEngine.UIModule");
            if (!game || !core || !ui)
                return false;

            MonoClass* baseList = mono_class_from_name(
                game, "ADOFAI.LevelEditor.Controls", "PropertyControl_List");
            MonoClass* rowClass = mono_class_from_name(game, "ADOFAI", "ListItem");
            MonoClass* eventClass = mono_class_from_name(game, "ADOFAI", "LevelEvent");
            MonoClass* editorClass = mono_class_from_name(game, "", "scnEditor");

            MonoClass* rectTransform = mono_class_from_name(
                core, "UnityEngine", "RectTransform");
            MonoClass* rectUtility = mono_class_from_name(
                ui, "UnityEngine", "RectTransformUtility");
            MonoClass* vector3 = mono_class_from_name(core, "UnityEngine", "Vector3");
            MonoClass* canvas = mono_class_from_name(ui, "UnityEngine", "Canvas");
            MonoClass* behaviour = mono_class_from_name(core, "UnityEngine", "Behaviour");
            MonoClass* screen = mono_class_from_name(core, "UnityEngine", "Screen");

            if (!baseList || !rowClass || !eventClass || !editorClass ||
                !rectTransform || !rectUtility || !vector3 || !canvas ||
                !behaviour || !screen)
                return false;

            g_api.clsDecorationsList = mono_class_from_name(
                game, "ADOFAI.LevelEditor.Controls", "PropertyControl_DecorationsList");
            g_api.fShownItems = mono_class_get_field_from_name(baseList, "shownItems");
            g_api.clsListItem = rowClass;
            g_api.fRowRect = mono_class_get_field_from_name(rowClass, "rt");
            g_api.fSourceEvent = mono_class_get_field_from_name(rowClass, "sourceLevelEvent");
            g_api.clsLevelEvent = eventClass;

            g_api.clsRectTransform = rectTransform;
            g_api.clsRectTransformUtility = rectUtility;
            g_api.clsVector3 = vector3;
            g_api.clsCanvas = canvas;
            g_api.clsBehaviour = behaviour;
            g_api.clsScnEditor = editorClass;
            g_api.fEditorInstance = mono_class_get_field_from_name(editorClass, "instance");
            g_api.fLevelEditorCanvas = mono_class_get_field_from_name(
                editorClass, "levelEditorCanvas");
            g_api.clsScreen = screen;

            if (!g_api.clsDecorationsList || !g_api.fShownItems || !g_api.fRowRect ||
                !g_api.fSourceEvent || !g_api.fEditorInstance ||
                !g_api.fLevelEditorCanvas)
                return false;

            if (!ResolveMethodOnClass(eventClass, "ContainsKey", 1, &g_api.mContainsKey) ||
                !ResolveMethodOnClass(eventClass, "get_Item", 1, &g_api.mGetDataItem) ||
                !ResolveMethodOnClass(rectTransform, "GetWorldCorners", 1,
                                      &g_api.mGetWorldCorners) ||
                !ResolveMethodOnClass(rectUtility, "WorldToScreenPoint", 2,
                                      &g_api.mWorldToScreenPoint) ||
                !ResolveMethodOnClass(canvas, "get_worldCamera", 0,
                                      &g_api.mGetWorldCamera) ||
                !ResolveMethodOnClass(behaviour, "get_enabled", 0,
                                      &g_api.mGetEnabled) ||
                !ResolveMethodOnClass(screen, "get_width", 0, &g_api.mGetScreenWidth) ||
                !ResolveMethodOnClass(screen, "get_height", 0, &g_api.mGetScreenHeight))
                return false;

            MonoDomain* domain = mono_domain_get ? mono_domain_get() : nullptr;
            if (!domain)
                return false;
            g_api.vtScnEditor = mono_class_vtable(domain, editorClass);
            if (!g_api.vtScnEditor)
                return false;
            mono_class_init(editorClass);
            return true;
        }

        bool GetEditorState(MonoObject** outCanvas, bool* outVisible,
                            float* outScreenW, float* outScreenH)
        {
            *outCanvas = nullptr;
            *outVisible = false;
            *outScreenW = 0.f;
            *outScreenH = 0.f;

            MonoObject* editor = nullptr;
            mono_field_static_get_value(g_api.vtScnEditor, g_api.fEditorInstance, &editor);
            if (!editor)
                return false;

            MonoObject* canvas = nullptr;
            mono_field_get_value(editor, g_api.fLevelEditorCanvas, &canvas);
            if (!canvas)
                return false;
            *outCanvas = canvas;

            MonoObject* enabled = Invoke(g_api.mGetEnabled, canvas, nullptr);
            *outVisible = UnboxBool(enabled);
            if (!*outVisible)
                return true;

            MonoObject* width = Invoke(g_api.mGetScreenWidth, nullptr, nullptr);
            MonoObject* height = Invoke(g_api.mGetScreenHeight, nullptr, nullptr);
            *outScreenW = (float)UnboxInt(width);
            *outScreenH = (float)UnboxInt(height);
            return *outScreenW > 0.f && *outScreenH > 0.f;
        }

        void ResolveListMethods(MonoClass* listClass)
        {
            if (!listClass || listClass == g_api.clsList)
                return;
            g_api.clsList = listClass;
            g_api.mListGetCount = mono_class_get_method_from_name(listClass, "get_Count", 0);
            g_api.mListGetItem = mono_class_get_method_from_name(listClass, "get_Item", 1);
        }

        bool ReadMaskingValue(MonoObject* levelEvent, const char* key, MonoDomain* domain,
                              int* outType)
        {
            *outType = 0;
            if (!levelEvent || !key || !domain || !mono_string_new)
                return false;

            MonoString* keyForContains = mono_string_new(domain, key);
            if (!keyForContains)
                return false;
            void* containsArgs[1] = { keyForContains };
            MonoObject* contains = Invoke(g_api.mContainsKey, levelEvent, containsArgs);
            if (!UnboxBool(contains))
                return false;

            // ContainsKey 的装箱 bool 可能触发分配；再次取键，避免跨调用依赖
            // 未被 GC 句柄固定的 MonoString 指针。
            MonoString* keyForValue = mono_string_new(domain, key);
            if (!keyForValue)
                return false;
            void* valueArgs[1] = { keyForValue };
            MonoObject* value = Invoke(g_api.mGetDataItem, levelEvent, valueArgs);
            if (!value || !mono_object_get_class || !mono_object_unbox ||
                !mono_class_get_name)
                return false;
            MonoClass* valueClass = mono_object_get_class(value);
            const char* className = valueClass ? mono_class_get_name(valueClass) : nullptr;
            if (!className)
                return false;

            // Usually the game stores a boxed MaskingType enum. Custom / migrated
            // levels can hold the serialized string or an Int32 instead.
            if (std::strcmp(className, "String") == 0)
            {
                MonoString* text = (MonoString*)value;
                gunichar2* chars = mono_string_chars ? mono_string_chars(text) : nullptr;
                if (!chars)
                    return false;
                char ascii[32] = {};
                int n = 0;
                while (chars[n] && n < (int)sizeof(ascii) - 1)
                {
                    const gunichar2 c = chars[n];
                    if (c >= '0' && c <= '9')
                        ascii[n] = (char)c;
                    else if (c == '-' && n == 0)
                        ascii[n] = '-';
                    else
                        break;
                    n++;
                }
                if (n > 0)
                {
                    *outType = std::atoi(ascii);
                }
                else
                {
                    const char* names[] = {
                        "VisibleOutsideMask", "VisibleInsideMask", "Mask", "None"
                    };
                    const int values[] = { 3, 2, 1, 0 };
                    for (int i = 0; i < 4; i++)
                    {
                        bool match = true;
                        for (int j = 0; names[i][j]; j++)
                        {
                            const gunichar2 a = chars[j];
                            const char b = names[i][j];
                            if (!a || (a | 0x20) != (gunichar2)(b | 0x20))
                            {
                                match = false;
                                break;
                            }
                        }
                        if (match)
                        {
                            *outType = values[i];
                            break;
                        }
                    }
                }
            }
            else if (std::strcmp(className, "Int32") == 0)
            {
                *outType = *(int32_t*)mono_object_unbox(value);
            }
            else if (std::strcmp(className, "MaskingType") == 0)
            {
                *outType = *(int32_t*)mono_object_unbox(value);
            }
            else
            {
                return false;
            }
            return *outType > 0 && *outType <= 3;
        }

        bool ReadMaskingType(MonoObject* levelEvent, MonoDomain* domain, int* outType)
        {
            // targetMaskingType is used by some migrated/new decoration data.
            return ReadMaskingValue(levelEvent, "maskingType", domain, outType) ||
                   ReadMaskingValue(levelEvent, "targetMaskingType", domain, outType) ||
                   ReadMaskingValue(levelEvent, "maskingMode", domain, outType);
        }

        bool ReadRowRect(MonoObject* canvas, MonoObject* camera, MonoObject* rowRect,
                         MonoDomain* domain, Row* row)
        {
            if (!canvas || !rowRect || !domain || !g_api.clsVector3 ||
                !g_api.mGetWorldCorners || !g_api.mWorldToScreenPoint)
                return false;

            MonoArray* corners = mono_array_new(domain, g_api.clsVector3, 4);
            if (!corners)
                return false;
            void* cornerArgs[1] = { corners };
            if (!InvokeVoid(g_api.mGetWorldCorners, rowRect, cornerArgs))
                return false;

            float minX = FLT_MAX, minY = FLT_MAX;
            float maxX = -FLT_MAX, maxY = -FLT_MAX;
            for (int i = 0; i < 4; i++)
            {
                Vec3* world = (Vec3*)mono_array_addr_with_size(
                    (MonoObject*)corners, (int)sizeof(Vec3), i);
                if (!world)
                    return false;
                void* screenArgs[2] = { camera, world };
                MonoObject* screen = Invoke(g_api.mWorldToScreenPoint, nullptr, screenArgs);
                if (!screen || !mono_object_unbox)
                    return false;
                Vec2 point = *(Vec2*)mono_object_unbox(screen);
                minX = std::min(minX, point.x);
                minY = std::min(minY, point.y);
                maxX = std::max(maxX, point.x);
                maxY = std::max(maxY, point.y);
            }
            if (!(maxX > minX) || !(maxY > minY))
                return false;

            row->left = minX;
            row->bottom = minY;
            row->right = maxX;
            row->top = maxY;
            return true;
        }

        void CollectRowsUnsafe(void* self, std::vector<Row>* rows,
                               float* screenW, float* screenH, bool* visible)
        {
            rows->clear();
            *visible = false;
            *screenW = 0.f;
            *screenH = 0.f;
            if (!self || !g_api.clsDecorationsList)
                return;

            MonoDomain* domain = mono_domain_get ? mono_domain_get() : nullptr;
            if (!domain)
                return;

            MonoObject* canvas = nullptr;
            bool canvasVisible = false;
            if (!GetEditorState(&canvas, &canvasVisible, screenW, screenH))
                return;
            *visible = canvasVisible;
            if (!canvasVisible)
                return;

            MonoObject* camera = Invoke(g_api.mGetWorldCamera, canvas, nullptr);

            MonoObject* listObj = nullptr;
            mono_field_get_value((MonoObject*)self, g_api.fShownItems, &listObj);
            if (!listObj)
                return;

            ResolveListMethods(mono_object_get_class(listObj));
            if (!g_api.mListGetCount || !g_api.mListGetItem)
                return;

            MonoObject* countObj = Invoke(g_api.mListGetCount, listObj, nullptr);
            int count = std::clamp(UnboxInt(countObj), 0, kMaxRows);
            rows->reserve((size_t)count);
            for (int i = 0; i < count; i++)
            {
                int32_t index = i;
                void* itemArgs[1] = { &index };
                MonoObject* item = Invoke(g_api.mListGetItem, listObj, itemArgs);
                if (!item)
                    continue;

                MonoObject* levelEvent = nullptr;
                mono_field_get_value(item, g_api.fSourceEvent, &levelEvent);
                int maskingType = 0;
                if (!ReadMaskingType(levelEvent, domain, &maskingType))
                    continue;

                MonoObject* rowRect = nullptr;
                mono_field_get_value(item, g_api.fRowRect, &rowRect);
                Row row;
                row.maskingType = maskingType;
                if (ReadRowRect(canvas, camera, rowRect, domain, &row))
                    rows->push_back(row);
            }
        }

        void CollectRowsSafe(void* self, std::vector<Row>* rows,
                             float* screenW, float* screenH, bool* visible)
        {
            bool ok = false;
#if defined(_MSC_VER)
            __try
            {
                CollectRowsUnsafe(self, rows, screenW, screenH, visible);
                ok = true;
            }
            __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION
                          ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
            {
            }
#else
            CollectRowsUnsafe(self, rows, screenW, screenH, visible);
            ok = true;
#endif
            if (!ok)
            {
                rows->clear();
                *visible = false;
                *screenW = 0.f;
                *screenH = 0.f;
            }
        }

        void __fastcall HK_LateUpdate(void* self)
        {
            if (g_origLateUpdate)
                g_origLateUpdate(self);

            if (!g_hookAttached.load(std::memory_order_relaxed))
                return;
            if (!Enabled() ||
                CheatState::GameQuitting.load(std::memory_order_relaxed) ||
                CheatState::ExitRequested.load(std::memory_order_relaxed))
            {
                ClearSnapshot();
                return;
            }

            std::vector<Row> rows;
            float screenW = 0.f, screenH = 0.f;
            bool visible = false;
            CollectRowsSafe(self, &rows, &screenW, &screenH, &visible);
            if (!visible)
                rows.clear();
            PublishSnapshot(rows, screenW, screenH);
        }

        bool InstallHookOnMainThread()
        {
            if (!ResolveGameApi())
                return false;

            MonoMethod* lateUpdate = mono_class_get_method_from_name(
                g_api.clsDecorationsList, "LateUpdate", 0);
            if (!lateUpdate)
            {
                Log::Printf("[EditorDisplay] PropertyControl_DecorationsList.LateUpdate not found");
                return false;
            }

            g_lateUpdateTarget = mono_compile_method(lateUpdate);
            if (!g_lateUpdateTarget)
            {
                Log::Printf("[EditorDisplay] mono_compile_method(LateUpdate) failed");
                return false;
            }

            g_origLateUpdate = (LateUpdate_t)g_lateUpdateTarget;
            LONG rv = DetourTransactionBegin();
            if (rv != NO_ERROR)
            {
                Log::Printf("[EditorDisplay] DetourTransactionBegin failed %ld", rv);
                return false;
            }
            DetourUpdateThread(GetCurrentThread());
            rv = DetourAttach((PVOID*)&g_origLateUpdate, (PVOID)HK_LateUpdate);
            if (rv == NO_ERROR)
                rv = DetourTransactionCommit();
            else
                DetourTransactionAbort();
            if (rv != NO_ERROR)
            {
                g_origLateUpdate = (LateUpdate_t)g_lateUpdateTarget;
                Log::Printf("[EditorDisplay] DetourAttach/Commit failed %ld", rv);
                return false;
            }

            g_hookAttached.store(true, std::memory_order_release);
            g_hookDetached.store(false, std::memory_order_relaxed);
            g_hookSettled.store(true, std::memory_order_relaxed);
            g_attachTries.store(0, std::memory_order_relaxed);
            Log::Printf("[EditorDisplay] LateUpdate hooked target=%p", g_lateUpdateTarget);
            return true;
        }

        void DetachHookOnMainThread()
        {
            if (g_hookAttached.load(std::memory_order_acquire))
            {
                LONG rv = DetourTransactionBegin();
                if (rv == NO_ERROR)
                {
                    DetourUpdateThread(GetCurrentThread());
                    rv = DetourDetach((PVOID*)&g_origLateUpdate, (PVOID)HK_LateUpdate);
                    if (rv == NO_ERROR)
                        rv = DetourTransactionCommit();
                    else
                        DetourTransactionAbort();
                }
                if (rv != NO_ERROR)
                {
                    Log::Printf("[EditorDisplay] detach transaction failed %ld", rv);
                    return;   // 保留 attached 状态，卸载循环下次重试
                }
                g_hookAttached.store(false, std::memory_order_release);
                Log::Printf("[EditorDisplay] LateUpdate unhooked");
            }
            g_origLateUpdate = (LateUpdate_t)g_lateUpdateTarget;
            ClearSnapshot();
            g_hookDetached.store(true, std::memory_order_relaxed);
            g_hookSettled.store(true, std::memory_order_relaxed);
        }
    }

    bool Enabled()
    {
        LoadEnabledOnce();
        return g_enabled.load(std::memory_order_relaxed);
    }

    void SetEnabled(bool enabled)
    {
        LoadEnabledOnce();
        g_enabled.store(enabled, std::memory_order_relaxed);
        I18N::Prefs::SetInt(kPrefKey, enabled ? 1 : 0);
        I18N::Prefs::Save();
        if (!enabled)
            ClearSnapshot();
        Log::Printf("[EditorDisplay] mask edges -> %d", enabled ? 1 : 0);
    }

    bool HookActive()
    {
        return g_hookAttached.load(std::memory_order_acquire);
    }

    bool HookSettled()
    {
        return g_hookSettled.load(std::memory_order_relaxed);
    }

    bool HookDetachRequested()
    {
        return g_hookDetachRequested.load(std::memory_order_relaxed);
    }

    void RequestHookDetach()
    {
        g_hookDetachRequested.store(true, std::memory_order_relaxed);
    }

    bool HookDetached()
    {
        return g_hookDetached.load(std::memory_order_relaxed);
    }

    void TickHookOnMainThread()
    {
        if (g_hookDetachRequested.load(std::memory_order_relaxed))
        {
            DetachHookOnMainThread();
            return;
        }
        if (g_hookSettled.load(std::memory_order_relaxed))
            return;

        if (!InstallHookOnMainThread())
        {
            int tries = g_attachTries.fetch_add(1, std::memory_order_relaxed) + 1;
            if (tries == 1 || (tries % 10) == 0)
                Log::Printf("[EditorDisplay] hook pending (try=%d)", tries);
            if (tries >= 40)
            {
                g_hookSettled.store(true, std::memory_order_relaxed);
                g_hookDetached.store(true, std::memory_order_relaxed);
                Log::Printf("[EditorDisplay] hook unavailable after %d tries", tries);
            }
        }
    }

    unsigned MaskColor(int maskingType)
    {
        switch (maskingType)
        {
        case 1:  return IM_COL32(245, 76, 76, 235);    // Mask / 隐藏并遮蔽
        case 2:  return IM_COL32(245, 204, 69, 235);   // VisibleInsideMask / 显示叠层
        case 3:  return IM_COL32(80, 166, 255, 235);   // VisibleOutsideMask / 隐藏叠层
        default: return 0;
        }
    }

    void DrawOverlay()
    {
        if (!Enabled() || !HookActive() ||
            CheatState::GameQuitting.load(std::memory_order_relaxed) ||
            CheatState::ExitRequested.load(std::memory_order_relaxed))
            return;

        Snapshot snapshot;
        {
            std::lock_guard<std::mutex> lock(g_cacheMutex);
            if (g_cache.rows.empty() || !g_cache.screenW || !g_cache.screenH)
                return;
            if ((DWORD)(GetTickCount() - g_cache.updatedTick) > kSnapshotMaxAgeMs)
                return;
            snapshot = g_cache;
        }

        ImGuiIO& io = ImGui::GetIO();
        if (io.DisplaySize.x <= 0.f || io.DisplaySize.y <= 0.f)
            return;
        const float sx = io.DisplaySize.x / snapshot.screenW;
        const float sy = io.DisplaySize.y / snapshot.screenH;
        if (!(sx > 0.f) || !(sy > 0.f))
            return;

        ImDrawList* draw = ImGui::GetBackgroundDrawList();
        if (!draw)
            return;
        draw->PushClipRect(ImVec2(0.f, 0.f), io.DisplaySize, true);
        for (const Row& row : snapshot.rows)
        {
            ImU32 color = MaskColor(row.maskingType);
            if (!color)
                continue;

            ImVec2 p0(row.left * sx, (snapshot.screenH - row.top) * sy);
            ImVec2 p1(row.right * sx, (snapshot.screenH - row.bottom) * sy);
            if (p1.x <= p0.x || p1.y <= p0.y)
                continue;
            if (p1.x < 0.f || p1.y < 0.f ||
                p0.x > io.DisplaySize.x || p0.y > io.DisplaySize.y)
                continue;

            draw->AddRectFilled(p0, p1, (color & 0x00FFFFFFu) | (24u << 24), 2.f);
            draw->AddRect(p0, p1, color, 2.f, 0, 2.f);
            draw->AddRectFilled(ImVec2(p0.x, p0.y + 1.f),
                                ImVec2(p0.x + 4.f, p1.y - 1.f), color, 1.f);
        }
        draw->PopClipRect();
    }
}
