use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
pub struct BenchReport {
    pub slide: String,
    pub model: String,
    pub tiles_requested: u64,
    pub tiles_embedded: u64,
    pub elapsed_seconds: f64,
    pub peak_bytes: u64,
}

impl BenchReport {
    pub fn throughput_tiles_per_second(&self) -> f64 {
        if self.elapsed_seconds <= 0.0 {
            return 0.0;
        }
        self.tiles_requested as f64 / self.elapsed_seconds
    }

    pub fn to_json(&self) -> serde_json::Result<String> {
        serde_json::to_string_pretty(self)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn throughput_is_stable_for_zero_time() {
        let report = BenchReport {
            slide: "demo".into(),
            model: "virchow".into(),
            tiles_requested: 10,
            tiles_embedded: 8,
            elapsed_seconds: 0.0,
            peak_bytes: 1,
        };
        assert_eq!(report.throughput_tiles_per_second(), 0.0);
    }
}
