use anyhow::Result;
use clap::Parser;
use pathocore_metrics::BenchReport;

#[derive(Debug, Parser)]
struct Args {
    #[arg(long, default_value = "demo")]
    slide: String,
    #[arg(long, default_value = "virchow")]
    model: String,
    #[arg(long, default_value_t = 32)]
    tiles: u64,
}

fn main() -> Result<()> {
    let args = Args::parse();
    let report = BenchReport {
        slide: args.slide,
        model: args.model,
        tiles_requested: args.tiles,
        tiles_embedded: 0,
        elapsed_seconds: 0.0,
        peak_bytes: 0,
    };
    println!("{}", report.to_json()?);
    Ok(())
}
