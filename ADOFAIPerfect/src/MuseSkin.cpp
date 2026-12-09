#include "MuseSkin.h"
#include "Lang.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

extern void* RenderHook_LoadTexture(const char* path);

namespace MuseSkin
{
    struct Vertex { float x, y, u, v; uint32_t color; };
    static_assert(sizeof(Vertex) == 20);
    struct Frame { std::vector<Vertex> vertices; std::vector<uint16_t> indices; bool interpolate = false; };
    struct Animation { float duration = 0.f; std::vector<Frame> frames; };
    struct Model { std::map<std::string, Animation> animations; void* texture = nullptr; };
    static std::map<std::string, Model> models;
    static double retryAt = -1.0;

    static bool Compatible(const Frame& first, const Frame& second)
    {
        if (first.vertices.size() != second.vertices.size() || first.indices != second.indices) return false;
        for (size_t index = 0; index < first.vertices.size(); index++)
            if (first.vertices[index].u != second.vertices[index].u || first.vertices[index].v != second.vertices[index].v) return false;
        return true;
    }

    static bool LoadMesh(const std::filesystem::path& path, Model& model)
    {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file || file.tellg() < 8 || file.tellg() > 64 * 1024 * 1024) return false;
        const auto fileSize = file.tellg();
        file.seekg(0);
        char magic[4];
        uint32_t count = 0;
        file.read(magic, 4).read(reinterpret_cast<char*>(&count), 4);
        if (memcmp(magic, "MSH1", 4) || count == 0 || count > 64) return false;
        for (uint32_t index = 0; index < count; index++)
        {
            char name[64];
            Animation animation;
            uint32_t frames = 0;
            file.read(name, 64).read(reinterpret_cast<char*>(&animation.duration), 4).read(reinterpret_cast<char*>(&frames), 4);
            if (!file || !memchr(name, 0, 64) || !std::isfinite(animation.duration) || animation.duration <= 0.f || frames < 2 || frames > 1800) return false;
            animation.frames.resize(frames);
            for (Frame& frame : animation.frames)
            {
                uint32_t vertices = 0, indices = 0;
                file.read(reinterpret_cast<char*>(&vertices), 4).read(reinterpret_cast<char*>(&indices), 4);
                if (!file || vertices > 65535 || indices > 300000 || indices % 3 ||
                    file.tellg() + static_cast<std::streamoff>(vertices * sizeof(Vertex) + indices * 2) > fileSize) return false;
                frame.vertices.resize(vertices);
                frame.indices.resize(indices);
                file.read(reinterpret_cast<char*>(frame.vertices.data()), vertices * sizeof(Vertex));
                file.read(reinterpret_cast<char*>(frame.indices.data()), indices * 2);
                if (!file) return false;
                for (const Vertex& vertex : frame.vertices)
                    if (!std::isfinite(vertex.x) || !std::isfinite(vertex.y) || !std::isfinite(vertex.u) || !std::isfinite(vertex.v) ||
                        fabsf(vertex.x) > 100000.f || fabsf(vertex.y) > 100000.f) return false;
                for (uint16_t vertex : frame.indices) if (vertex >= vertices) return false;
            }
            for (size_t frame = 0; frame + 1 < animation.frames.size(); frame++)
                animation.frames[frame].interpolate = Compatible(animation.frames[frame], animation.frames[frame + 1]);
            if (!model.animations.emplace(name, std::move(animation)).second) return false;
        }
        return file.tellg() == fileSize;
    }

    static std::filesystem::path SkinDirectory()
    {
        HMODULE module = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&SkinDirectory), &module);
        wchar_t modulePath[32768] = {};
        GetModuleFileNameW(module, modulePath, 32768);
        const auto directory = std::filesystem::path(modulePath).parent_path();
        wchar_t configured[32768] = {};
        GetPrivateProfileStringW(L"MuseSkin", L"Directory", L"", configured, 32768, (directory / L"muse_skin.ini").c_str());
        const auto valid = [](const std::filesystem::path& path) {
            std::error_code error;
            return std::filesystem::is_regular_file(path / L"amiya.mesh", error);
        };
        if (configured[0] && valid(configured)) return configured;
        std::error_code error;
        const auto working = std::filesystem::current_path(error) / L"MuseSkin";
        if (!error && valid(working)) return working;
        auto candidate = directory;
        for (int index = 0; index < 4; index++, candidate = candidate.parent_path())
            if (valid(candidate / L"MuseSkin")) return candidate / L"MuseSkin";
        return {};
    }

    bool Ready()
    {
        if (models.size() == 4) return true;
        if (ImGui::GetTime() < retryAt) return false;
        retryAt = ImGui::GetTime() + 3.0;
        const auto directory = SkinDirectory();
        if (directory.empty()) return false;
        std::map<std::string, Model> loaded;
        const char* names[] = { "amiya", "ground", "air", "double" };
        for (const char* name : names)
        {
            Model& model = loaded[name];
            if (!LoadMesh(directory / (std::string(name) + ".mesh"), model)) return false;
            const auto texturePath = (directory / ((std::string(name) == "ground" || std::string(name) == "air") ? "enemies.png" : std::string(name) + ".png")).u8string();
            model.texture = RenderHook_LoadTexture(reinterpret_cast<const char*>(texturePath.c_str()));
            if (!model.texture) return false;
        }
        models = std::move(loaded);
        return true;
    }

    const char* StatusText()
    {
        static const int loaded = I18N::Register("阿米娅动画皮肤已加载 · MuseSkin", "阿米婭動畫皮膚已載入 · MuseSkin", "Amiya animation skin loaded · MuseSkin", "アーミヤのアニメーション読み込み済み · MuseSkin", "Анимации Амии загружены · MuseSkin");
        static const int missing = I18N::Register("皮肤未加载：将完整 MuseSkin 文件夹放在注入器的工作目录。", "皮膚未載入：將完整 MuseSkin 資料夾放在注入器的工作目錄。", "Skin unavailable: place the complete MuseSkin folder in the injector's working directory.", "スキン未読込：MuseSkin フォルダー一式をインジェクターの作業フォルダーに置いてください。", "Скин недоступен: поместите папку MuseSkin в рабочий каталог инжектора.");
        return I18N::Tr(Ready() ? loaded : missing);
    }

    static const Animation* Find(const Model& model, const char* name)
    {
        const auto found = model.animations.find(name);
        return found == model.animations.end() ? nullptr : &found->second;
    }

    float Duration(const char* model, const char* animation)
    {
        if (!Ready()) return 0.f;
        const auto found = models.find(model);
        const Animation* clip = found == models.end() ? nullptr : Find(found->second, animation);
        return clip ? clip->duration : 0.f;
    }

    struct Pose { const Frame* first; const Frame* second; float fraction; };
    static Pose Sample(const Animation& animation, double seconds, bool loop)
    {
        if (loop) seconds = fmod(std::max(0.0, seconds), animation.duration);
        const float frame = static_cast<float>(std::clamp(seconds / animation.duration, 0.0, 1.0) * (animation.frames.size() - 1));
        const size_t index = static_cast<size_t>(frame);
        const Frame& first = animation.frames[index];
        return { &first, first.interpolate ? &animation.frames[index + 1] : &first, first.interpolate ? frame - index : 0.f };
    }

    static Vertex SampleVertex(const Pose& pose, size_t index)
    {
        Vertex result = pose.first->vertices[index];
        const Vertex& next = pose.second->vertices[index];
        result.x += (next.x - result.x) * pose.fraction;
        result.y += (next.y - result.y) * pose.fraction;
        const float alpha = static_cast<float>(result.color >> 24) + (static_cast<float>(next.color >> 24) - (result.color >> 24)) * pose.fraction;
        result.color = (result.color & 0xFFFFFF) | (static_cast<uint32_t>(alpha) << 24);
        return result;
    }

    bool Draw(ImDrawList* draw, const char* model, const char* animation, double seconds, ImVec2 origin, float scale,
        bool loop, float alpha, const char* previous, double previousSeconds, float blend)
    {
        if (!draw || !Ready()) return false;
        const auto found = models.find(model);
        if (found == models.end()) return false;
        const Animation* clip = Find(found->second, animation);
        if (!clip) return false;
        const Pose pose = Sample(*clip, seconds, loop);
        Pose transition = pose;
        bool mixing = false;
        if (previous && blend < 1.f)
        {
            const Animation* old = Find(found->second, previous);
            if (old)
            {
                transition = Sample(*old, previousSeconds, strcmp(previous, "run") == 0 || strcmp(previous, "press") == 0);
                mixing = Compatible(*pose.first, *transition.first);
                if (!mixing)
                {
                    Draw(draw, model, previous, previousSeconds, origin, scale,
                        strcmp(previous, "run") == 0 || strcmp(previous, "press") == 0, alpha * (1.f - blend));
                    alpha *= blend;
                }
            }
        }
        draw->PushTexture(reinterpret_cast<ImTextureID>(found->second.texture));
        draw->PrimReserve(static_cast<int>(pose.first->indices.size()), static_cast<int>(pose.first->vertices.size()));
        const unsigned int base = draw->_VtxCurrentIdx;
        for (uint16_t index : pose.first->indices) draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + index));
        for (size_t index = 0; index < pose.first->vertices.size(); index++)
        {
            Vertex vertex = SampleVertex(pose, index);
            if (mixing)
            {
                const Vertex old = SampleVertex(transition, index);
                vertex.x = old.x + (vertex.x - old.x) * blend;
                vertex.y = old.y + (vertex.y - old.y) * blend;
            }
            const ImU32 color = (vertex.color & 0xFFFFFF) | (static_cast<uint32_t>((vertex.color >> 24) * std::clamp(alpha, 0.f, 1.f)) << 24);
            draw->PrimWriteVtx(ImVec2(origin.x + vertex.x * scale, origin.y + vertex.y * scale), ImVec2(vertex.u, vertex.v), color);
        }
        draw->PopTexture();
        return true;
    }
}
