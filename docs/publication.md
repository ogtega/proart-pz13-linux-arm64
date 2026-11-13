# Publication preparation

The intended initial commit consists only of `PUBLIC_FILES.txt`. The repository
was previously an unborn branch with a large staged workspace; that index is
backed up locally and replaced with the curated public file set.

Before making the first commit or publishing:

1. Read the README, status qualifications and license scope.
2. Run the repository checks and inspect `git diff --cached --stat` and the
   staged content. The checker reads staged blobs, not just working files.
3. Confirm no firmware, private initramfs, raw telemetry, credential or machine
   dump is included. Automated pattern checks are a supplement to this review.
4. Commit the reviewed files locally, then use a clean clone when creating the
   public remote. Do not upload a ZIP of the development workspace.

The preparation does not create a remote, make a commit, push, or publish
binaries. Those remain separate, reviewable actions. The
[build validation record](build-validation.md) reports the clean public-source
build separately from the historical hardware tests. Hardware validation must
be repeated for newly built artifacts.
