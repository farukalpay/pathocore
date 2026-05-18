// Author: Faruk Alpay
// Do not remove this notice.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

namespace pathocore {

struct WorkClassBudget {
  std::uint32_t class_id = 0u;
  std::uint32_t max_items = 0u;
  double max_seconds = 0.0;
};

struct WorkBudget {
  std::uint32_t max_items = 0u;
  double max_seconds = 0.0;
  std::uint32_t starvation_frame_limit = 0u;
  double starvation_priority_per_frame = 0.0;
  std::vector<WorkClassBudget> class_budgets;
};

struct WorkItem {
  std::uint64_t id = 0u;
  std::uint32_t class_id = 0u;
  double priority = 0.0;
  double estimated_seconds = 0.0;
  std::uint32_t virtual_backlog_frames = 0u;
  std::uint64_t sequence = 0u;
  std::size_t payload_index = 0u;
};

struct WorkDiagnostics {
  std::size_t queued_items = 0u;
  std::size_t selected_items = 0u;
  std::size_t deferred_items = 0u;
  std::size_t budget_exhausted_items = 0u;
  double queued_seconds = 0.0;
  double selected_seconds = 0.0;
  std::uint32_t max_virtual_backlog_frames = 0u;
};

struct WorkSelection {
  std::vector<WorkItem> selected;
  std::vector<WorkItem> deferred;
  WorkDiagnostics diagnostics{};
};

struct WorkCostSample {
  std::uint32_t class_id = 0u;
  double seconds = 0.0;
};

struct WorkCostEstimate {
  std::uint32_t class_id = 0u;
  double mean_seconds = 0.0;
  double peak_seconds = 0.0;
  std::uint64_t sample_count = 0u;
};

class WorkCostModel {
public:
  void clear();
  void observe(WorkCostSample sample);
  [[nodiscard]] double estimate(std::uint32_t class_id, double fallback_seconds) const;
  [[nodiscard]] std::optional<WorkCostEstimate> estimateFor(std::uint32_t class_id) const;
  [[nodiscard]] std::vector<WorkCostEstimate> estimates() const;

private:
  struct ClassEstimate {
    double mean_seconds = 0.0;
    double peak_seconds = 0.0;
    std::uint64_t sample_count = 0u;
  };

  std::unordered_map<std::uint32_t, ClassEstimate> estimates_;
};

class WorkQueue {
public:
  void clear();
  void reserve(std::size_t count);
  void enqueue(WorkItem item);
  [[nodiscard]] WorkSelection select(const WorkBudget &budget) const;
  [[nodiscard]] const std::vector<WorkItem> &items() const {
    return items_;
  }

private:
  std::vector<WorkItem> items_;
};

} // namespace pathocore
