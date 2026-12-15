#pragma once
// HTDemucs (or any model with a "mix" [1,2,N] input and a "stems" [1,4,2,N] output) on ONNX Runtime's CPU.
#include <memory>
#include <string>

namespace spud
{
class OnnxStemModel
{
public:
    // library: the ONNX Runtime shared library to load; model: the .onnx file. Check error after constructing.
    OnnxStemModel (const std::string& library, const std::string& model, int threads);
    ~OnnxStemModel();
    bool run (const float* in, float* out);   // one stemSegment chunk, as spud::StemModel
    std::string error;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace spud
