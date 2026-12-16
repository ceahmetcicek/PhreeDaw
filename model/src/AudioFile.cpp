#include <phree/model/AudioFile.h>

#include <cmath>

namespace phree::model
{

bool isValid (const AudioFile& file) noexcept
{
    return file.id != 0
        && ! file.path.empty() && file.path.size() <= maxAudioPathBytes
        && file.lengthSamples > 0
        && std::isfinite (file.sampleRate)
        && file.sampleRate >= 1000.0 && file.sampleRate <= 768000.0
        && file.channels >= 1 && file.channels <= 32;
}

} // namespace phree::model
