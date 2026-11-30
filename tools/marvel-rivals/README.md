# PTTG Marvel Rivals Roster Updater

Unofficial fan-project utility for refreshing the playable Marvel Rivals hero roster.

## Data source
- Source index: https://rivals.gs/
- Hero profiles: https://rivals.gs/heroes/<slug>/
- rivals.gs states that its hero data is read from game files after patches, and unreleased heroes are listed separately.
- The updater reads hero names, explicit role labels, and portrait image URLs. It stores external image URLs rather than rehosting image files.

## Workflow
- Runs manually through GitHub Actions or daily.
- Scans playable hero profile links and fetches each profile.
- Requires at least 50 hero profiles, one explicit role per profile, and a portrait URL for every hero.
- Stops without writing roster files if it sees ambiguity, duplicates, missing roles, missing images, or an unexpectedly small roster.
- Creates or updates a pull request with heroes.json and metadata.json. It does not push roster changes directly to main.

## First-time setup
1. Merge the feature pull request into main.
2. In GitHub, open Settings -> Actions -> General -> Workflow permissions. Allow read and write permissions, then enable the separate checkbox Allow GitHub Actions to create and approve pull requests. The workflow needs both settings to create/update the review PR.
3. Open Actions -> Update Marvel Rivals roster -> Run workflow.
4. Review the generated roster PR and merge it after checking names, roles, and portrait links.
5. Open the admin page at /PTTG/tools/marvel-rivals/admin/.

## Files
- admin/index.html: browser-based admin and roster viewer.
- scripts/update_roster.py: scraper and fail-closed validation.
- requirements.txt: Python dependencies.
- data/heroes.json: generated playable-hero roster.
- data/metadata.json: source, count, role totals, and scan timestamp.
- .github/workflows/update-marvel-roster.yml: scheduled/manual workflow.

## Notes
- The admin page links to GitHub Actions for the authenticated manual run; it does not expose a GitHub token in browser JavaScript.
- Website markup may change. If extraction is no longer unambiguous, the scanner fails and does not publish a partial roster.
- Names, logos, character likenesses, and artwork remain the property of their owners. This project is unofficial and does not imply affiliation or endorsement.
