#include "LoadCurve.h"
#include <cmath>

namespace rhythm_difficulty
{
    LoadCurve::LoadCurve(const OneHandParameters &parameters) : longFrom_(parameters.longFatigueHits)
    {
        const auto graphGaps = static_cast<std::size_t>(std::ceil(parameters.heldSpeed.back().hits)) - 1;
        const std::size_t gaps = std::max<std::size_t>(graphGaps, 1);
        table_.reserve(gaps + 2);
        table_.push_back(0.0);
        for (std::size_t gap = 1; gap <= gaps; ++gap)
            table_.push_back(std::pow(HeldRatio(static_cast<double>(gap + 1), parameters), -parameters.speedPower));
        // ReadTable reads one value past the one it is at.
        table_.push_back(table_.back());
        atLongFrom_ = ReadTable(table_, longFrom_);
    }

    LoadCurve::Load LoadCurve::Short(double age, double ownGaps) const
    {
        if (!HasShortLoad(age))
            return {};
        const double from = ReadTable(table_, age);
        return {ReadTable(table_, std::min(age + ownGaps, longFrom_)) - from, atLongFrom_ - from};
    }

    LoadCurve::Load LoadCurve::Long(double age, double ownGaps) const
    {
        if (age + ownGaps <= longFrom_)
            return {0.0, table_.back() - atLongFrom_};
        const double from = ReadTable(table_, std::max(age, longFrom_));
        return {ReadTable(table_, age + ownGaps) - from, table_.back() - from};
    }

    RecoveryCurve::RecoveryCurve(const OneHandParameters &parameters)
    {
        // A gap as long as the load's own gap takes nothing.
        points_.push_back({.multiple = 1.0, .left = 0.0});
        for (const auto &point : parameters.recovery)
            points_.push_back({.multiple = point.multiple, .left = std::log1p(-point.share)});
    }

    double RecoveryCurve::Share(double multiple) const
    {
        if (multiple <= points_.front().multiple || points_.size() == 1)
            return 0.0;
        std::size_t next = 1;
        while (next + 1 < points_.size() && multiple > points_[next].multiple)
            ++next;
        const auto &from = points_[next - 1], &to = points_[next];
        const double reach = (multiple - from.multiple) / (to.multiple - from.multiple);
        return -std::expm1(from.left + reach * (to.left - from.left));
    }

    double RecoveredShare(double multiple, const OneHandParameters &parameters)
    {
        return RecoveryCurve(parameters).Share(multiple);
    }
} // namespace rhythm_difficulty
