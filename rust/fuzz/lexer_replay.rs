#[path = "replay.rs"]
mod replay;

use std::collections::BTreeSet;

use table::{parse, RaggedPolicy};

#[test]
fn every_lexer_seed_replays_with_bounded_limits() {
    let seeds = replay::load_seeds("lexer");
    let mut visited = BTreeSet::new();
    for seed in &seeds {
        assert!(
            visited.insert(seed.path.clone()),
            "duplicate lexer seed replay"
        );
        let options = replay::options(seed.mode, false, RaggedPolicy::Truncate);
        let first = parse(&seed.bytes, options);
        let second = parse(&seed.bytes, options);
        assert_eq!(
            first, second,
            "lexer replay is nondeterministic: {}",
            seed.stem
        );
    }
    assert_eq!(
        visited.len(),
        seeds.len(),
        "a committed lexer seed was skipped"
    );
}
