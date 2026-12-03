#[path = "replay.rs"]
mod replay;

use std::collections::BTreeSet;

use table::{parse, RaggedPolicy};

#[test]
fn every_parser_seed_replays_across_explicit_semantic_policies() {
    let seeds = replay::load_seeds("parser");
    let policies = [
        RaggedPolicy::Error,
        RaggedPolicy::PadEmpty,
        RaggedPolicy::Truncate,
    ];
    let mut visited = BTreeSet::new();
    for seed in &seeds {
        assert!(
            visited.insert(seed.path.clone()),
            "duplicate parser seed replay"
        );
        for header_present in [false, true] {
            for ragged in policies {
                let options = replay::options(seed.mode, header_present, ragged);
                let first = parse(&seed.bytes, options);
                let second = parse(&seed.bytes, options);
                assert_eq!(
                    first, second,
                    "parser replay is nondeterministic: {}",
                    seed.stem
                );
            }
        }
    }
    assert_eq!(
        visited.len(),
        seeds.len(),
        "a committed parser seed was skipped"
    );
}
