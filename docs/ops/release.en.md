# Release and PR policy

[中文](release.md)

## Title and types

Use the [template](../../.github/PULL_REQUEST_TEMPLATE.en.md) for the entire branch diff. Use one primary type and a short outcome in the title, for example `Fix: Restore preview after reconnecting the card`. Keep all options and select every applicable type, including the primary one. Describe mixed changes separately.

Feature adds a capability. Fix corrects behavior. Improvement covers experience or performance. Refactor changes internal structure. Security changes protection boundaries. Documentation includes contributor rules. Tests include validation tools. Build/CI covers dependencies, builds and pipelines. Release covers versions, release notes and release procedures.

## Body

Keep all sections and checklist items. Remove prompts and explain changes in English and Chinese. Explain inapplicable fields. Screenshots and recordings are optional and never gate merging.

- Link related issues, PRDs or ADRs. Distinguish user impact, internal changes and exclusions.
- Include commands, results and CI links. Explain skipped checks. For hardware, record model, OS, capture mode and measurement method per [P0](../testing/p0.en.md). Host tests cannot establish device output.
- Assess interfaces, data, configuration, permissions and performance. Describe affected consumers, migration and rollback limits for breaking changes. Explain any changes to security boundaries.
- Cover builds, environment, manual steps, rollback and release notes. Explain why any are unnecessary. Check verified items only and explain outstanding items.

## Merge and release

Open a draft PR from the topic branch to upstream main. Verify both branches and the latest SHA. Require the automatic full upstream PR run described in the [test guide](../testing/README.en.md). Quick runs provide feedback only. Recheck after pushes. Pending approval and skipped mandatory checks do not qualify. Obtain Neon Cat review and user authorization. Module replacements also require P1 parity and affected device checks.

Before release verify the full run for the actual upstream main merge SHA, release notes and authorization. After publishing verify the tag target, artifacts and visibility. Passing PR checks alone does not establish publication.
