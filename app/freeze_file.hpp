#pragma once
// A frozen track's file (freeze.cpp): 32-bit float stereo WAV with its `frzt` chunk of bar lines. Written whole under
// a ".part" name; read back refusing anything half-understood (a 16-bit one from before 2026-12-02 still reads).

#include <string>
#include <vector>

#include "apotheca/engine.hpp"

namespace apotheca {

bool writeFrozenWav(const std::string& path, const std::vector<float>& left, const std::vector<float>& right, const std::vector<FrozenLine>& lines, int rate, long long songFrames, int scaleKey, int scaleKind, int swing);
bool readFrozenWav(const std::string& path, std::vector<float>& left, std::vector<float>& right, std::vector<FrozenLine>& lines, int& rate, long long& songFrames, int& scaleKey, int& scaleKind, int& swing);

} // namespace apotheca
