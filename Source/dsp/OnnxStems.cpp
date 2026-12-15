#include "OnnxStems.h"
#include "Stems.h"
#define ORT_API_MANUAL_INIT
#include <onnxruntime_cxx_api.h>
#if defined(_WIN32)
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>
#else
 #include <dlfcn.h>
#endif

namespace spud
{
struct OnnxStemModel::Impl
{
    Ort::Env env { nullptr };
    Ort::Session session { nullptr };
};

// ONNX Runtime is loaded by full path from a renamed copy next to the plugin, so another plugin's
// onnxruntime.dll in the same DAW can't clash with ours. It stays loaded once loaded (ONNX Runtime can't unload).
static const OrtApi* loadApi (const std::string& library, std::string& error)
{
    static const OrtApi* api = nullptr;
    if (api != nullptr) return api;
    using GetBase = const OrtApiBase* (ORT_API_CALL*)();
    GetBase getBase = nullptr;
#if defined(_WIN32)
    std::wstring w ((size_t) MultiByteToWideChar (CP_UTF8, 0, library.c_str(), -1, nullptr, 0), L'\0');
    MultiByteToWideChar (CP_UTF8, 0, library.c_str(), -1, w.data(), (int) w.size());
    if (auto h = LoadLibraryExW (w.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH))
        getBase = reinterpret_cast<GetBase> (reinterpret_cast<void*> (GetProcAddress (h, "OrtGetApiBase")));
#else
    if (auto h = dlopen (library.c_str(), RTLD_NOW | RTLD_LOCAL))
        getBase = reinterpret_cast<GetBase> (dlsym (h, "OrtGetApiBase"));
#endif
    if (getBase == nullptr) { error = "Couldn't load " + library; return nullptr; }
    api = getBase()->GetApi (ORT_API_VERSION);
    if (api == nullptr) error = "This ONNX Runtime is too old for Spud Sampler";
    return api;
}

OnnxStemModel::OnnxStemModel (const std::string& library, const std::string& model, int threads) : impl (std::make_unique<Impl>())
{
    const OrtApi* api = loadApi (library, error);
    if (api == nullptr) return;
    Ort::InitApi (api);
    try
    {
        impl->env = Ort::Env (ORT_LOGGING_LEVEL_ERROR, "SpudSampler");
        Ort::SessionOptions o;
        o.SetIntraOpNumThreads (threads);
        o.SetInterOpNumThreads (1);
        o.DisableCpuMemArena();   // gives the memory back between chunks instead of holding a peak's worth
        o.AddConfigEntry ("session.intra_op.allow_spinning", "0");   // idle threads sleep, so the DAW keeps its CPU
        o.SetGraphOptimizationLevel (GraphOptimizationLevel::ORT_ENABLE_ALL);
#if defined(_WIN32)
        std::wstring w ((size_t) MultiByteToWideChar (CP_UTF8, 0, model.c_str(), -1, nullptr, 0), L'\0');
        MultiByteToWideChar (CP_UTF8, 0, model.c_str(), -1, w.data(), (int) w.size());
        impl->session = Ort::Session (impl->env, w.c_str(), o);
#else
        impl->session = Ort::Session (impl->env, model.c_str(), o);
#endif
    }
    catch (const std::exception& e) { error = e.what(); }
}

OnnxStemModel::~OnnxStemModel() = default;

bool OnnxStemModel::run (const float* in, float* out)
{
    if (! error.empty()) return false;
    try
    {
        const auto mem = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
        const int64_t inShape[] = { 1, 2, stemSegment }, outShape[] = { 1, stemCount, 2, stemSegment };
        auto x = Ort::Value::CreateTensor<float> (mem, const_cast<float*> (in), (size_t) 2 * stemSegment, inShape, 3);
        auto y = Ort::Value::CreateTensor<float> (mem, out, (size_t) stemCount * 2 * stemSegment, outShape, 4);
        const char* inName = "mix";
        const char* outName = "stems";
        impl->session.Run (Ort::RunOptions { nullptr }, &inName, &x, 1, &outName, &y, 1);
        return true;
    }
    catch (const std::exception& e) { error = e.what(); return false; }
}
} // namespace spud
