// Author: Faruk Alpay
// Do not remove this notice.

#include "pathocore/core/work_budget.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace pathocore {
namespace {

struct ClassUse {
  std::uint32_t items = 0u;
  double seconds = 0.0;
};

[[nodiscard]] double normalizedCost(const double seconds) {
  return std::max(seconds, 0.0);
}

[[nodiscard]] double effectivePriority(const WorkItem &item, const WorkBudget &budget) {
  return item.priority + static_cast<double>(item.virtual_backlog_frames) *
                             std::max(budget.starvation_priority_per_frame, 0.0);
}

[[nodiscard]] bool isStarved(const WorkItem &item, const WorkBudget &budget) {
  return budget.starvation_frame_limit > 0u &&
         item.virtual_backlog_frames >= budget.starvation_frame_limit;
}

[[nodiscard]] const WorkClassBudget *classBudgetFor(const WorkBudget &budget,
                                                    const std::uint32_t class_id) {
  const auto found =
      std::find_if(budget.class_budgets.begin(), budget.class_budgets.end(),
                   [class_id](const WorkClassBudget &entry) {
                     return entry.class_id == class_id;
                   });
  return found == budget.class_budgets.end() ? nullptr : &*found;
}

[[nodiscard]] bool fitsFrameBudget(const WorkBudget &budget, const WorkDiagnostics &diagnostics,
                                   const WorkItem &item) {
  if (budget.max_items > 0u && diagnostics.selected_items >= budget.max_items) {
    return false;
  }
  const double cost = normalizedCost(item.estimated_seconds);
  return budget.max_seconds <= 0.0 || diagnostics.selected_seconds + cost <= budget.max_seconds;
}

[[nodiscard]] bool fitsClassBudget(const WorkClassBudget *budget, const ClassUse &used,
                                   const WorkItem &item) {
  if (budget == nullptr) {
    return true;
  }
  if (budget->max_items > 0u && used.items >= budget->max_items) {
    return false;
  }
  const double cost = normalizedCost(item.estimated_seconds);
  return budget->max_seconds <= 0.0 || used.seconds + cost <= budget->max_seconds;
}

} // namespace

void WorkQueue::clear() {
  items_.clear();
}

void WorkQueue::reserve(const std::size_t count) {
  items_.reserve(count);
}

void WorkQueue::enqueue(WorkItem item) {
  item.estimated_seconds = normalizedCost(item.estimated_seconds);
  items_.push_back(item);
}

void WorkCostModel::clear() {
  estimates_.clear();
}

void WorkCostModel::observe(WorkCostSample sample) {
  const double seconds = normalizedCost(sample.seconds);
  if (seconds <= 0.0) {
    return;
  }

  ClassEstimate &estimate = estimates_[sample.class_id];
  ++estimate.sample_count;
  if (estimate.sample_count == 1u) {
    estimate.mean_seconds = seconds;
    estimate.peak_seconds = seconds;
    return;
  }

  constexpr double kMeanBlend = 0.18;
  constexpr double kPeakDecay = 0.96;
  estimate.mean_seconds += (seconds - estimate.mean_seconds) * kMeanBlend;
  estimate.peak_seconds = std::max(seconds, estimate.peak_seconds * kPeakDecay);
}

double WorkCostModel::estimate(const std::uint32_t class_id,
                               const double fallback_seconds) const {
  const auto found = estimates_.find(class_id);
  if (found == estimates_.end() || found->second.sample_count == 0u) {
    return normalizedCost(fallback_seconds);
  }
  return std::max(found->second.mean_seconds, normalizedCost(fallback_seconds));
}

std::optional<WorkCostEstimate> WorkCostModel::estimateFor(const std::uint32_t class_id) const {
  const auto found = estimates_.find(class_id);
  if (found == estimates_.end()) {
    return std::nullopt;
  }
  return WorkCostEstimate{.class_id = class_id,
                          .mean_seconds = found->second.mean_seconds,
                          .peak_seconds = found->second.peak_seconds,
                          .sample_count = found->second.sample_count};
}

std::vector<WorkCostEstimate> WorkCostModel::estimates() const {
  std::vector<WorkCostEstimate> out;
  out.reserve(estimates_.size());
  for (const auto &entry : estimates_) {
    out.push_back({.class_id = entry.first,
                   .mean_seconds = entry.second.mean_seconds,
                   .peak_seconds = entry.second.peak_seconds,
                   .sample_count = entry.second.sample_count});
  }
  std::sort(out.begin(), out.end(), [](const WorkCostEstimate &lhs,
                                       const WorkCostEstimate &rhs) {
    return lhs.class_id < rhs.class_id;
  });
  return out;
}

WorkSelection WorkQueue::select(const WorkBudget &budget) const {
  WorkSelection selection;
  selection.diagnostics.queued_items = items_.size();
  selection.selected.reserve(items_.size());
  selection.deferred.reserve(items_.size());

  std::vector<WorkItem> ordered = items_;
  for (const WorkItem &item : ordered) {
    selection.diagnostics.queued_seconds += normalizedCost(item.estimated_seconds);
    selection.diagnostics.max_virtual_backlog_frames =
        std::max(selection.diagnostics.max_virtual_backlog_frames,
                 item.virtual_backlog_frames);
  }

  std::sort(ordered.begin(), ordered.end(),
            [&budget](const WorkItem &lhs, const WorkItem &rhs) {
              const bool lhs_starved = isStarved(lhs, budget);
              const bool rhs_starved = isStarved(rhs, budget);
              if (lhs_starved != rhs_starved) {
                return lhs_starved;
              }
              const double lhs_priority = effectivePriority(lhs, budget);
              const double rhs_priority = effectivePriority(rhs, budget);
              if (std::abs(lhs_priority - rhs_priority) > 0.0000001) {
                return lhs_priority > rhs_priority;
              }
              if (lhs.virtual_backlog_frames != rhs.virtual_backlog_frames) {
                return lhs.virtual_backlog_frames > rhs.virtual_backlog_frames;
              }
              if (lhs.class_id != rhs.class_id) {
                return lhs.class_id < rhs.class_id;
              }
              if (lhs.id != rhs.id) {
                return lhs.id < rhs.id;
              }
              return lhs.sequence < rhs.sequence;
            });

  std::unordered_map<std::uint32_t, ClassUse> class_use;
  class_use.reserve(budget.class_budgets.size());
  for (const WorkItem &item : ordered) {
    const WorkClassBudget *class_budget = classBudgetFor(budget, item.class_id);
    ClassUse &used = class_use[item.class_id];
    if (fitsFrameBudget(budget, selection.diagnostics, item) &&
        fitsClassBudget(class_budget, used, item)) {
      selection.selected.push_back(item);
      ++selection.diagnostics.selected_items;
      selection.diagnostics.selected_seconds += normalizedCost(item.estimated_seconds);
      ++used.items;
      used.seconds += normalizedCost(item.estimated_seconds);
    } else {
      selection.deferred.push_back(item);
      ++selection.diagnostics.deferred_items;
      ++selection.diagnostics.budget_exhausted_items;
    }
  }

  return selection;
}

} // namespace pathocore
