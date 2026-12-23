# Releasing

Prepare a `## X.Y.Z` section in the root `CHANGELOG.md` and commit it
before tagging. Prerelease versions may use a suffix such as `-rc.1`.
The release workflow extracts the matching section using
`scripts/release-notes.py`.

## Release process

1. Review the changes and prepare the changelog section.
2. Commit the release preparation and ensure the commit is on `main`.
3. After approval to release, push the `vX.Y.Z` tag pointing to that commit.
4. Review the GitHub Actions release run and approve the `release-approval`
   environment when required.
5. Verify the GitHub release assets and the npm publication job.

The release workflow builds native archives for Linux and macOS on x64 and
ARM64, verifies checksums, and publishes the GitHub release with `SHA256SUMS`.
It then publishes the tested Linux x64 JavaScript package to npm through
the `npm` environment. Prereleases use a separate npm distribution tag.

## Preview and verification

The Release workflow supports manual dispatch for build and test previews.
Dispatch does not publish. Run `python3 scripts/release-notes.py X.Y.Z` to
check the changelog section before tagging.

The release workflow requires contents write permission for GitHub
publication and an npm trusted publisher configured for the repository.
Environment approval requirements are managed in GitHub settings.
