#pragma once

#include <vector>

#include <juce_core/juce_core.h>

namespace phly::core
{
//==============================================================================
/** Kesirli (fractional) gecikme okuma — modülasyonlu gecikme hatları için.

    Koro, flanger ve benzeri efektlerde okuma konumu sürekli kayar; aradaki
    örnek 4 nokta / 3. derece **Hermite** (Catmull-Rom) ile üretilir.

    Neden doğrusal enterpolasyon değil? Doğrusal okuma, kayan gecikmede
    duyulur bir tiz kaybı ve "zımpara" gürültüsü bırakır — ucuz koro/flanger
    efektlerinin tanınan sesi budur. Hermite bunu bastırır ve bu efektlerin
    kalitesini belirleyen tek en önemli ayrıntıdır.

    Bu başlık PAYLAŞIMLIDIR: aynı okuma iki modülde iki kez yazılırsa biri
    düzeltilip diğeri unutulur.
*/
namespace fractional_delay
{
    /** 4 nokta, 3. derece Hermite enterpolasyonu (Catmull-Rom). */
    inline float hermite (float y0, float y1, float y2, float y3, float t) noexcept
    {
        const auto c0 = y1;
        const auto c1 = 0.5f * (y2 - y0);
        const auto c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const auto c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);

        return ((c3 * t + c2) * t + c1) * t + c0;
    }

    /** Dairesel tampondan `delaySamples` kadar geriden okur.

        @param line          dairesel tampon
        @param writeIndex    bir sonraki YAZMA konumu
        @param delaySamples  gecikme (örnek; kesirli olabilir) */
    inline float read (const std::vector<float>& line, int writeIndex, float delaySamples) noexcept
    {
        const auto length = (int) line.size();

        if (length < 4)
            return 0.0f;

        const auto clamped = juce::jlimit (1.0f, (float) (length - 3), delaySamples);
        const auto position = (float) writeIndex - clamped;
        const auto wrapped = position < 0.0f ? position + (float) length : position;

        const auto index = (int) wrapped;
        const auto fraction = wrapped - (float) index;

        const auto* data = line.data();

        // Away from the ends of the line the four points sit side by side.
        if (index >= 1 && index + 2 < length)
            return hermite (data[index - 1], data[index], data[index + 1], data[index + 2], fraction);

        // At the seam each point wraps. The index is 0 .. length here, so the
        // points are within one length of the line and a compare wraps them.
        // The modulo stays for an index far outside (a write index beyond the
        // line): it is two divisions per point, which used to be most of what
        // a chorus cost.
        const auto at = [data, length] (int i)
        {
            if (i < 0)
                i += length;
            else if (i >= length)
                i -= length;

            if (i < 0 || i >= length)
                i = ((i % length) + length) % length;

            return data[i];
        };

        return hermite (at (index - 1), at (index), at (index + 1), at (index + 2), fraction);
    }
} // namespace fractional_delay
} // namespace phly::core
