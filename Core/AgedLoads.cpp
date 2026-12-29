#include "AgedLoads.h"
#include "LoadCurve.h"
#include <array>
#include <immintrin.h>
#include <intrin.h>

namespace rhythm_difficulty
{
    namespace
    {
        // The hits worked out at once; their loads are added up in as many sums.
        constexpr std::size_t Lanes = 4;
        using LaneSums = std::array<double, Lanes>;

        double Total(const LaneSums &sums)
        {
            return (sums[0] + sums[1]) + (sums[2] + sums[3]);
        }

        bool DetectAvx2()
        {
            // The leaves and bits of the CPUID instruction.
            constexpr int FeatureLeaf = 1, ExtendedLeaf = 7;
            constexpr int SavesAvxState = 1 << 27, Avx2 = 1 << 5;
            // The system keeps the SSE and the AVX registers of a thread.
            constexpr unsigned long long KeptRegisters = 0b110;
            std::array<int, 4> leaves{}, features{}, extended{};
            __cpuid(leaves.data(), 0);
            if (leaves[0] < ExtendedLeaf)
                return false;
            __cpuid(features.data(), FeatureLeaf);
            if ((features[2] & SavesAvxState) == 0 || (_xgetbv(0) & KeptRegisters) != KeptRegisters)
                return false;
            __cpuidex(extended.data(), ExtendedLeaf, 0);
            return (extended[1] & Avx2) != 0;
        }

        // ReadTable for four numbers of gaps.
        __m256d ReadTableFourTimes(std::span<const double> table, __m256d gaps)
        {
            const auto reached = _mm256_min_pd(gaps, _mm256_set1_pd(static_cast<double>(table.size() - 2)));
            const auto whole = _mm256_cvttpd_epi32(reached);
            const auto from = _mm256_i32gather_pd(table.data(), whole, sizeof(double));
            const auto to = _mm256_i32gather_pd(table.data() + 1, whole, sizeof(double));
            const auto part = _mm256_sub_pd(reached, _mm256_cvtepi32_pd(whole));
            return _mm256_add_pd(from, _mm256_mul_pd(_mm256_sub_pd(to, from), part));
        }
    } // namespace

    void AgedLoads::Add(const AgedHit &hit)
    {
        timesMs_.push_back(hit.timeMs);
        ownGapsMs_.push_back(hit.ownGapMs);
        ownGaps_.push_back(hit.ownGaps);
        amounts_.push_back(hit.amount);
    }

    bool AgedLoads::HasAvx2()
    {
        static const bool has = DetectAvx2();
        return has;
    }

    double AgedLoads::LoadAt(double nowMs, std::span<const double> table) const
    {
        return HasAvx2() ? LoadFourAtOnce(nowMs, table) : LoadOneByOne(nowMs, table);
    }

    double AgedLoads::LoadOf(std::size_t index, double nowMs, std::span<const double> table) const
    {
        const double age = (nowMs - timesMs_[index]) / ownGapsMs_[index];
        return amounts_[index] * (ReadTable(table, age + ownGaps_[index]) - ReadTable(table, age));
    }

    double AgedLoads::LoadOneByOne(double nowMs, std::span<const double> table) const
    {
        LaneSums sums{};
        for (std::size_t index = 0; index < Count(); ++index)
            sums[index % Lanes] += LoadOf(index, nowMs, table);
        return Total(sums);
    }

    double AgedLoads::LoadFourAtOnce(double nowMs, std::span<const double> table) const
    {
        const auto now = _mm256_set1_pd(nowMs);
        auto lanes = _mm256_setzero_pd();
        std::size_t index = 0;
        for (; index + Lanes <= Count(); index += Lanes)
        {
            const auto since = _mm256_sub_pd(now, _mm256_loadu_pd(&timesMs_[index]));
            const auto age = _mm256_div_pd(since, _mm256_loadu_pd(&ownGapsMs_[index]));
            const auto until = _mm256_add_pd(age, _mm256_loadu_pd(&ownGaps_[index]));
            const auto gained = _mm256_sub_pd(ReadTableFourTimes(table, until), ReadTableFourTimes(table, age));
            lanes = _mm256_add_pd(lanes, _mm256_mul_pd(_mm256_loadu_pd(&amounts_[index]), gained));
        }
        LaneSums sums{};
        _mm256_storeu_pd(sums.data(), lanes);
        for (; index < Count(); ++index)
            sums[index % Lanes] += LoadOf(index, nowMs, table);
        return Total(sums);
    }

    void AgedLoads::DropSpent(double nowMs, std::span<const double> table, double negligible)
    {
        std::size_t kept = 0;
        for (std::size_t index = 0; index < Count(); ++index)
        {
            const double age = (nowMs - timesMs_[index]) / ownGapsMs_[index];
            if (amounts_[index] * (table.back() - ReadTable(table, age)) <= negligible)
                continue;
            timesMs_[kept] = timesMs_[index];
            ownGapsMs_[kept] = ownGapsMs_[index];
            ownGaps_[kept] = ownGaps_[index];
            amounts_[kept] = amounts_[index];
            ++kept;
        }
        for (auto *numbers : {&timesMs_, &ownGapsMs_, &ownGaps_, &amounts_})
            numbers->resize(kept);
    }
} // namespace rhythm_difficulty
