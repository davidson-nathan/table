#[path = "replay.rs"]
mod replay;

use std::collections::BTreeSet;

use table::{marshal, parse, HeaderMode, Options, RaggedPolicy};

#[test]
fn every_marshal_seed_replays_with_bounded_canonical_encoding() {
    let seeds = replay::load_seeds("marshal");
    let mut visited = BTreeSet::new();
    for seed in &seeds {
        assert!(
            visited.insert(seed.path.clone()),
            "duplicate marshal seed replay"
        );
        let header_present = seed.stem.starts_with("header-");
        let ragged = if seed.stem.contains("pad-shape") {
            RaggedPolicy::PadEmpty
        } else if seed.stem.contains("truncate-shape") {
            RaggedPolicy::Truncate
        } else {
            RaggedPolicy::Error
        };
        let options = replay::options(seed.mode, header_present, ragged);
        if let Ok(table) = parse(&seed.bytes, options) {
            let encoded = marshal(
                Some(&table),
                Options {
                    mode: seed.mode,
                    limits: replay::bounded_limits(),
                    ..Options::default()
                },
            )
            .expect("canonical marshal of parsed seed");
            let reparsed = parse(
                &encoded,
                Options {
                    mode: seed.mode,
                    header: if table.header_present() {
                        HeaderMode::Present
                    } else {
                        HeaderMode::Absent
                    },
                    ragged,
                    limits: replay::bounded_limits(),
                },
            )
            .expect("canonical seed output reparses");
            assert!(
                table.equal_content(&reparsed),
                "marshal changed values: {}",
                seed.stem
            );
            assert_eq!(
                marshal(
                    Some(&reparsed),
                    Options {
                        mode: seed.mode,
                        limits: replay::bounded_limits(),
                        ..Options::default()
                    }
                )
                .expect("idempotent marshal"),
                encoded,
                "marshal is not idempotent: {}",
                seed.stem
            );
        }
    }
    assert_eq!(
        visited.len(),
        seeds.len(),
        "a committed marshal seed was skipped"
    );
}
