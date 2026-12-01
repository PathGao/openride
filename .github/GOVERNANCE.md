# Repository governance

Adopted baseline: **2026-09-16, Markpad labels** from [PathGao/governance](https://github.com/PathGao/PathGao/tree/main/governance).
Adopted [source snapshot](https://github.com/PathGao/PathGao/tree/43bb1cd567f5c6b5a2bde44bfcd8a3e03d63e669/governance).
Updates are reviewed and copied manually; there is no automatic inheritance.

## Workflow

Use the short PR template. `Closes #123` or `Fixes #123` closes a completed issue
on merge. For partial work, use `Related to #123` and state what remains. There
is no release-confirmation or inactivity-close automation.

The ten shared labels use Markpad's names, colors and descriptions.
`question` is a usage question; `needs info` waits for reporter input;
`awaiting decision` waits for a maintainer decision; `planned` means accepted.
`Final_Check_Request` is a manual marker for confirmation or incomplete work.
Keep those issues open with normal references until complete; no bot acts on it.
The full set is defined in [labels.json](labels.json).

## Maintenance

[settings.json](settings.json) and [rulesets/](rulesets/) are desired GitHub
configuration, applied through the API as described in the baseline guide.
Committing these files alone does not change repository settings. Main requires
PRs and blocks deletion/force pushes; administrators retain a recovery bypass.
Release tags matching `v*` cannot be updated/deleted, except `v*-test*` tags.

Preview label changes from the repository root:

```sh
./Tools/sync-labels.sh PathGao/openride
```

Add `--apply` to create/update the declared labels. Labels outside the manifest
are preserved. Adoption explicitly removes the unused defaults `wontfix`,
`good first issue`, `help wanted`, `invalid` and `duplicate` after checking usage.
A zero-change preview alone does not verify that cleanup.

## Project differences

**E1. Required status checks are not applied yet.** CI exists
([workflows/](workflows/), described in
[docs/DEVELOPMENT.md](../docs/DEVELOPMENT.md) section 7) but has not run on
GitHub yet, so main still has no required status checks. After each of these
jobs has a successful run on GitHub, add them to
[rulesets/main.json](rulesets/main.json) as `required_status_checks` and apply
the ruleset:

| Workflow | Job (check name) |
|---|---|
| `firmware` | `host-test`, `sim`, `proto` |
| `android` | `android` |

These workflows have no path filter, so the checks report on every PR. The
`hardware` jobs (`adapter`, `mainboard`, `enclosure`) run only when
`hardware/**` changes; a required check skipped by a path filter never reports
and would block unrelated PRs, so they stay optional. `sifli` runs only by hand.

**E2. No license has been selected yet.** This adoption adds no LICENSE file.
