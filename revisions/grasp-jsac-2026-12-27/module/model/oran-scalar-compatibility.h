/* Author: Abdul Wadud. JSAC GRASP revision, 2026-12-08. */
#ifndef ORAN_SCALAR_COMPATIBILITY_H
#define ORAN_SCALAR_COMPATIBILITY_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace ns3
{

// Effective values have already been resolved against one shared state and
// clamped by the caller. Larger priority/fairness values favor retention.
struct OranScalarProposal
{
    double effectiveValue;
    int priority;
    uint64_t fairness;
};

struct OranScalarSelection
{
    std::vector<bool> compatible;
    std::size_t representative = 0;
    std::size_t retained = 0;
    uint64_t incompatiblePairs = 0;
};

// Exact scalar Stage 1: lexmax(cardinality, sum(priority), sum(fairness)).
// Sorting + sliding windows take O(n log n); the graph edge count is obtained
// from the compatible pair count without constructing an O(n^2) adjacency.
inline OranScalarSelection
SelectOranScalarWindow(const std::vector<OranScalarProposal>& proposals, double tolerance)
{
    if (!std::isfinite(tolerance) || tolerance < 0.0)
        throw std::invalid_argument("Scalar compatibility tolerance must be finite and nonnegative");
    OranScalarSelection out;
    out.compatible.resize(proposals.size(), false);
    if (proposals.empty())
        return out;
    for (const auto& p : proposals)
        if (!std::isfinite(p.effectiveValue))
            throw std::invalid_argument("Scalar proposal must be finite");
    std::vector<std::size_t> order(proposals.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return proposals[a].effectiveValue < proposals[b].effectiveValue;
    });
    std::size_t left = 0, bestLeft = 0, bestRight = 0;
    int64_t prioritySum = 0;
    uint64_t fairnessSum = 0, compatiblePairs = 0;
    std::tuple<std::size_t, int64_t, uint64_t> best{0, 0, 0};
    for (std::size_t right = 0; right < order.size(); ++right)
    {
        prioritySum += proposals[order[right]].priority;
        fairnessSum += proposals[order[right]].fairness;
        while (proposals[order[right]].effectiveValue -
                   proposals[order[left]].effectiveValue > tolerance)
        {
            prioritySum -= proposals[order[left]].priority;
            fairnessSum -= proposals[order[left]].fairness;
            ++left;
        }
        compatiblePairs += right - left;
        const auto score = std::make_tuple(right - left + 1, prioritySum, fairnessSum);
        if (score > best)
        {
            best = score;
            bestLeft = left;
            bestRight = right;
        }
    }
    out.retained = bestRight - bestLeft + 1;
    out.incompatiblePairs = proposals.size() * (proposals.size() - 1) / 2 - compatiblePairs;
    out.representative = order[bestLeft];
    for (std::size_t i = bestLeft; i <= bestRight; ++i)
    {
        const auto index = order[i];
        out.compatible[index] = true;
        const auto& p = proposals[index];
        const auto& selected = proposals[out.representative];
        if (std::make_tuple(p.priority, p.fairness) >
            std::make_tuple(selected.priority, selected.fairness))
            out.representative = index;
    }
    return out;
}

} // namespace ns3
#endif
