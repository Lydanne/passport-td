---
name: passport-publish
description: Publish an AI Passport app through GitHub Releases and then submit the same verified merged firmware to the FoloToy community. Use for the two-platform release workflow or when the user invokes passport-publish.
---

<p align="right"><a href="SKILL.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Publish an AI Passport App

Run the authorized release in order. Publish the intended source and firmware on GitHub, then submit the public GitHub download to the FoloToy AI Passport community. Use the same bytes on both platforms.

## Establish the release target

- Read `AGENTS.md`, the application README and Git status. Identify the intended source commit, application name, GitHub repository and target branch from the user's request and existing remotes. In a fork, verify the destination belongs to the creator. Preserve unrelated work.
- Check existing tags and releases. Follow the project's version convention, such as `v0.2.0-passport-td`. Resume an existing release only if its tag resolves to the intended commit. Follow a user's request to release on a single platform through that platform's own workflow.
- Reuse authorization for operations already in scope. Ask when the repository, scope or platform authorization is genuinely missing. Treat hardware flashing as a separate operation.

## Publish on GitHub first

1. Follow the repository's [release procedure](../../docs/development/ci/CI-build-and-release.md). Review changes since the previous release, prepare the required bilingual changelog and public release notes, and use `passport-build` to run the applicable validation. The deliverable is the merged `FoloToy-AI-Passport-full.bin` for installation at `0x0`.
2. Publish the authorized commit and tag to the creator's repository. Track the build and release jobs for that exact tag and commit. If the repository supports dispatch and the tag did not start a run, dispatch the workflow for the same tag. For an authorized manual release, use a merged image verified by `tools/archive_firmware.py` for the intended source and build configuration. Review existing assets before uploading.
3. Read back the published release and download its merged image. Compare it byte-for-byte by SHA-256 with the independent verified source image. For this repository's Actions workflow, that is the build artifact from the successful release run for the same tag and commit. For manual upload, use the verified local archive. Different builds of the same source may have different hashes. Resolve a mismatch before submitting to FoloToy.

The verifier reads GitHub's release metadata and local files. Set `release_repo` to the creator's `owner/repo`, `release_tag` to the verified tag, and `publish_skill` to this skill's directory. Use separate download locations. For the bundled workflow, use `gh run download "$release_run" --repo "$release_repo" --name "passport-$release_tag" --dir verified` after checking the run's commit and conclusion.

```bash
gh api "repos/$release_repo/releases/tags/$release_tag" > release.json
gh release download "$release_tag" --repo "$release_repo" \
  --pattern FoloToy-AI-Passport-full.bin --dir release-download
python3 "$publish_skill/scripts/verify_release_asset.py" \
  --repo "$release_repo" --tag "$release_tag" --metadata release.json \
  --asset release-download/FoloToy-AI-Passport-full.bin \
  --reference verified/FoloToy-AI-Passport-full.bin
```

## Submit to FoloToy

1. Load the official publisher through the [community procedure](../../docs/development/release/publish-to-community.md). Pin the destination to `https://ai-passport.folotoy.cn` for this workflow. Use the verified GitHub download above as the firmware and the public GitHub repository page as the source link.
2. Prepare Chinese and English titles, descriptions and separate operating instructions. Use the actual app's controls and behavior. For an update, compare against the published revision and write separate release notes. Select an exact portrait `3:4` cover and suitable optional gallery images. Open every final file intended for upload and check the artwork and sample data before running the official publisher's validation and preview.
3. Follow the official publisher's account authorization and approval flow. Use the creator's one-time grant only for its specified creation or update. For browser authorization, let the creator authorize the account on the official site. Show the prepared preview before submitting and apply approval that covers it. Keep passwords and credentials out of messages, command arguments, repository files and logs.
4. Read the account's submission state before creating or updating. Match any existing play by owner, ID and source. Reuse the receipt for an already-submitted version. An existing pending revision or an ambiguous target needs resolution before a new submission. After submitting, read back the project and revision. If the response is uncertain, query the existing submission and follow the official publisher's retry rules.

## Report and resume

Report the GitHub tag, release URL, firmware SHA-256 and validation results. Report the FoloToy project and revision ID with their verified status and a management or public link where applicable. Describe `pending` as submitted for review. If creator authorization is still pending, hand off the completed preview and official authorization page. Reuse the verified GitHub release when resuming the community submission.
