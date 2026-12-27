<!--
PR of a mistake whose feature is already merged, into the base branch. Before the release: an observation, without an issue. In a released version: a BUGFIX issue. While the feature is open the fix is a commit on its branch, without a PR.
Title: the symbol of the BUGFIX, what is right again, then the number of the BUGFIX, without one that of the feature: `❌ Keep the selection after an undo (#123)`.
-->

<!-- One or two sentences: what went wrong for the user. -->

Closes #<bugfix>
<!-- Without an issue instead: Observation <n> of <link of the pull request of the feature> -->

## Cause

<!-- Why it happened, with a link to the file and line. -->

-

## Changes

<!-- What is different now, one bullet each. -->

-

## Tests

<!-- The steps that show it without this fix; a crash also has one unit test, red before it. A box only for what is proven now, ticked. -->

- Played, wrong before the fix:
- Unit test, only for a crash:
- Not compiled, not run.

## Not in this PR

<!-- The same mistake in other places, with issue links. Remove the section if there is none. -->
