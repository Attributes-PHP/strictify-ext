---
name: new-release-description
description: Load when the user asks what is on main, wants a release description or GitHub release body for the upcoming release of this repository, or asks what is unreleased since the latest vX.Y.Z tag (e.g. "write the release description", "what changed on main", "what is unreleased since v1.4.0"). Compares main with the latest release, proposes the next version and produces brief, paste-ready Markdown. Never publishes.
---

# Release description

Describe `main`: everything it carries that the latest published `vX.Y.Z`
release does not, and which version that delta warrants. The tag is the baseline,
not the subject. Print the Markdown; do not publish, tag, push or write a file.

## 1. Establish the baseline and the delta

```bash
git fetch --tags origin                             # local clones lag behind
git describe --tags --abbrev=0 origin/main           # baseline: newest release on main
git log --oneline <baseline>..origin/main            # the delta under review
git diff --stat <baseline>..origin/main
```

- The baseline is the newest tag reachable from `main`, not the newest tag in the
  repository: a tag cut on another branch is not a release of `main`.
- An empty delta leaves nothing to describe and no version to propose. Say so in
  one line and stop; do not dress up an empty release.
- The description covers the delta. Name the baseline tag in a `Since <tag>`
  line under the title, so the reader knows what it is compared against.

## 2. Read the sources, never guess

- `docs/changelog.md` is authoritative for wording: `## Unreleased` accumulates
  every entry added since the last cut, `## Recent history` holds older ones. It
  is not split per version, so keep only the entries whose commit sits inside the
  delta: `git show <sha> -- docs/changelog.md` for each commit in
  `<baseline>..origin/main`. An entry already present at the baseline shipped in
  that release and does not belong here.
- The delta outranks the changelog in both directions: a `feat:` with no entry is
  still worth a bullet, and an entry with no matching commit in the delta is not.
- `git show --stat <sha>` for every commit you plan to mention. A `fix:` can
  touch only tests, a `chore:` can hide a behaviour change, and a `docs:` commit
  can carry the only description of one.
- `docs/api.md` is generated from `stubs/`; a diff there follows a stub change
  and is never a feature of its own.

## 3. Separate user-facing from housekeeping

User-facing: `feat:`/`fix:` commits touching `src/`, `stubs/`, or behaviour in
`docs/`. Housekeeping: `chore:` (dependency bumps, formatting, build,
metadata), `ci:`, `skill:`, `test:`, site-only doc refreshes. Only user-facing
work earns a real bullet.

## 4. Propose the next version

Bump the baseline by semantic versioning, from the highest signal in the delta:

| Highest signal present | Bump | From `v1.4.0` |
| --- | --- | --- |
| a bullet in `## Breaking changes` | major | `v2.0.0` |
| an entry under `### Added`, or any new attribute, parameter or behaviour | minor | `v1.5.0` |
| only fixes, reworded behaviour, housekeeping | patch | `v1.4.1` |

- The changelog section decides, because it is the user-facing claim: an entry
  under `### Added` is a minor bump even when its commit says `fix:`, and an
  entry under `### Changed` that only corrects a broken path is a patch. Fall
  back to the commit type when an entry is missing.
- Below `1.0`, a break takes the minor slot instead of the major one.
- Compute it rather than eyeballing it: parse `<major>.<minor>.<patch>` from the
  baseline, bump exactly one field, zero the ones after it.
- A delta with nothing user-facing earns a patch at most. An empty delta earns
  no version at all.
- If the user already named a version, use theirs and say so instead of arguing.

## 5. Shape the description

```markdown
# vX.Y.Z

One sentence on what the release changes.

Since `vA.B.C`, a <patch|minor|major> bump: <the signal that decided it>.

## Added
## Changed
## Fixed

## Breaking changes

## Housekeeping
```

- The title is the proposed version, not the baseline. The `Since` line names the
  baseline, the bump size, and the one signal that decided it, so a human can
  override the call.
- One fact per bullet, brief sentences, sentence case. Include only the sections
  that have content, in the order above.
- `## Breaking changes` gets one bullet per behaviour that breaks code written
  against the baseline: the `**BC note:**` entries inside the delta, plus any
  shipped rule the delta changes even when the changelog describes it without
  that marker. Each bullet names the old and the new behaviour.
- Keep `## Housekeeping` terse: one line per item, or a single collapsed line
  when it is all dependency bumps and CI edits.
- At most one short PHP code block, and only when prose cannot show the change
  (a new attribute, a changed resolution rule). Release descriptions carry no
  `// doctest: run` marker.
- Target roughly 250 words of prose. A reader must learn what breaks within 30
  seconds.

## 6. Check before printing

- Every claim traces to a commit or changelog entry you actually read. No
  invented version numbers, dates, links, contributor credits or advisory IDs.
- The `Since` line carries the tag `git describe --tags --abbrev=0 origin/main`
  returned, and the description mentions nothing that is already in that tag.
- The proposed version differs from the baseline in exactly one field, and that
  field is the highest signal the delta actually contains.
- `strictify.h` defines `EXTENSION_VERSION` by hand and has been stale (`1.0.0`)
  while tags moved on. Compare `grep EXTENSION_VERSION strictify.h` against the
  baseline tag and flag a mismatch in one line after the block instead of quietly
  restating it. Do not change the file.

## 7. Output

Print the Markdown inside a fenced `markdown` block, with at most one line of
context before it and one line of caveats after it. Stop there: no
`gh release create`, no `gh release edit`, no tag, no push.
