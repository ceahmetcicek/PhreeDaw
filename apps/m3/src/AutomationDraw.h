#pragma once

#include <phree/model/Project.h>

#include <cstdint>
#include <vector>

namespace phree::m3
{

/**
    Serbest otomasyon çizimi (ADR 0092): bir fırça izinin kapladığı aralıktaki
    eski noktaları yenileriyle değiştirir.

    `start` ve `end` ters verilebilir; aralık normalize edilir. `stroke`
    noktaları örnek numarasına göre sıralanır ve **aynı örnekte son değer
    kazanır** (fırça geri dönerse son konum geçerlidir). Aralık dışındaki
    noktalar aynen korunur, sonuç örnek numarasına göre artan sırada döner.
    Negatif fırça örnekleri 0'a çekilir.

    Değerlerin parametre aralığında olması çağıranın sorumluluğundadır; bu
    fonksiyon yalnız zaman çizelgesini birleştirir.
*/
[[nodiscard]] std::vector<model::AutomationPoint> replaceAutomationSpan (
    const std::vector<model::AutomationPoint>& points,
    std::int64_t start, std::int64_t end,
    const std::vector<model::AutomationPoint>& stroke);

} // namespace phree::m3
