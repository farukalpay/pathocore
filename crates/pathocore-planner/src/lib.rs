use serde::{Deserialize, Serialize};
use std::cmp::Ordering;

#[derive(Debug, Clone, Copy, Serialize, Deserialize, PartialEq)]
pub struct TileCandidate {
    pub id: u64,
    pub class_id: u32,
    pub priority: f64,
    pub estimated_seconds: f64,
    pub bytes: u64,
    pub backlog_frames: u32,
}

#[derive(Debug, Clone, Copy, Serialize, Deserialize, PartialEq)]
pub struct PlannerBudget {
    pub max_tiles: u32,
    pub max_seconds: f64,
    pub max_bytes: u64,
    pub starvation_frame_limit: u32,
    pub starvation_priority_per_frame: f64,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
pub struct PlannerSelection {
    pub selected: Vec<u64>,
    pub deferred: Vec<u64>,
    pub selected_seconds: f64,
    pub selected_bytes: u64,
}

fn effective_priority(tile: &TileCandidate, budget: PlannerBudget) -> f64 {
    tile.priority
        + f64::from(tile.backlog_frames) * budget.starvation_priority_per_frame.max(0.0)
}

fn starved(tile: &TileCandidate, budget: PlannerBudget) -> bool {
    budget.starvation_frame_limit > 0 && tile.backlog_frames >= budget.starvation_frame_limit
}

pub fn select_tiles(mut tiles: Vec<TileCandidate>, budget: PlannerBudget) -> PlannerSelection {
    tiles.sort_by(|lhs, rhs| {
        let lhs_starved = starved(lhs, budget);
        let rhs_starved = starved(rhs, budget);
        if lhs_starved != rhs_starved {
            return rhs_starved.cmp(&lhs_starved);
        }
        effective_priority(rhs, budget)
            .partial_cmp(&effective_priority(lhs, budget))
            .unwrap_or(Ordering::Equal)
            .then_with(|| rhs.backlog_frames.cmp(&lhs.backlog_frames))
            .then_with(|| lhs.class_id.cmp(&rhs.class_id))
            .then_with(|| lhs.id.cmp(&rhs.id))
    });

    let mut selected = Vec::new();
    let mut deferred = Vec::new();
    let mut selected_seconds = 0.0;
    let mut selected_bytes = 0u64;

    for tile in tiles {
        let fits_tiles = budget.max_tiles == 0 || selected.len() < budget.max_tiles as usize;
        let fits_seconds =
            budget.max_seconds <= 0.0 || selected_seconds + tile.estimated_seconds.max(0.0) <= budget.max_seconds;
        let fits_bytes = budget.max_bytes == 0 || selected_bytes.saturating_add(tile.bytes) <= budget.max_bytes;
        if fits_tiles && fits_seconds && fits_bytes {
            selected.push(tile.id);
            selected_seconds += tile.estimated_seconds.max(0.0);
            selected_bytes = selected_bytes.saturating_add(tile.bytes);
        } else {
            deferred.push(tile.id);
        }
    }

    PlannerSelection {
        selected,
        deferred,
        selected_seconds,
        selected_bytes,
    }
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct PcTileCandidate {
    pub id: u64,
    pub class_id: u32,
    pub priority: f64,
    pub estimated_seconds: f64,
    pub bytes: u64,
    pub backlog_frames: u32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct PcPlannerBudget {
    pub max_tiles: u32,
    pub max_seconds: f64,
    pub max_bytes: u64,
    pub starvation_frame_limit: u32,
    pub starvation_priority_per_frame: f64,
}

impl From<PcTileCandidate> for TileCandidate {
    fn from(value: PcTileCandidate) -> Self {
        Self {
            id: value.id,
            class_id: value.class_id,
            priority: value.priority,
            estimated_seconds: value.estimated_seconds,
            bytes: value.bytes,
            backlog_frames: value.backlog_frames,
        }
    }
}

impl From<PcPlannerBudget> for PlannerBudget {
    fn from(value: PcPlannerBudget) -> Self {
        Self {
            max_tiles: value.max_tiles,
            max_seconds: value.max_seconds,
            max_bytes: value.max_bytes,
            starvation_frame_limit: value.starvation_frame_limit,
            starvation_priority_per_frame: value.starvation_priority_per_frame,
        }
    }
}

#[no_mangle]
pub extern "C" fn pathocore_planner_select_ids(
    candidates: *const PcTileCandidate,
    candidate_count: usize,
    budget: PcPlannerBudget,
    selected_out: *mut u64,
    selected_capacity: usize,
) -> usize {
    if candidates.is_null() || selected_out.is_null() || candidate_count == 0 || selected_capacity == 0 {
        return 0;
    }
    let input = unsafe { std::slice::from_raw_parts(candidates, candidate_count) };
    let selection = select_tiles(input.iter().copied().map(TileCandidate::from).collect(), budget.into());
    let count = selection.selected.len().min(selected_capacity);
    let out = unsafe { std::slice::from_raw_parts_mut(selected_out, selected_capacity) };
    out[..count].copy_from_slice(&selection.selected[..count]);
    count
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn priority_and_budget_select_tiles() {
        let tiles = vec![
            TileCandidate { id: 1, class_id: 0, priority: 0.1, estimated_seconds: 0.1, bytes: 64, backlog_frames: 0 },
            TileCandidate { id: 2, class_id: 0, priority: 0.9, estimated_seconds: 0.1, bytes: 64, backlog_frames: 0 },
            TileCandidate { id: 3, class_id: 0, priority: 0.2, estimated_seconds: 0.1, bytes: 64, backlog_frames: 0 },
        ];
        let selection = select_tiles(
            tiles,
            PlannerBudget {
                max_tiles: 2,
                max_seconds: 1.0,
                max_bytes: 1024,
                starvation_frame_limit: 0,
                starvation_priority_per_frame: 0.0,
            },
        );
        assert_eq!(selection.selected, vec![2, 3]);
        assert_eq!(selection.deferred, vec![1]);
    }

    #[test]
    fn starvation_overrides_base_priority() {
        let tiles = vec![
            TileCandidate { id: 1, class_id: 0, priority: 0.95, estimated_seconds: 0.1, bytes: 64, backlog_frames: 0 },
            TileCandidate { id: 2, class_id: 0, priority: 0.1, estimated_seconds: 0.1, bytes: 64, backlog_frames: 20 },
        ];
        let selection = select_tiles(
            tiles,
            PlannerBudget {
                max_tiles: 1,
                max_seconds: 1.0,
                max_bytes: 1024,
                starvation_frame_limit: 10,
                starvation_priority_per_frame: 0.01,
            },
        );
        assert_eq!(selection.selected, vec![2]);
    }
}
