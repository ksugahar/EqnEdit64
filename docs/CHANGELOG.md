# Changelog

## 3.1.9

- Backspace and Delete remove one visible item at a time; primes and empty `cases` blocks are deleted as one unit, and Undo restores the caret where it was.
- Equations reopen from saved TeX with the structure they were saved with: slash fractions, primes, frown/smile, an nth root with an empty index, the empty last row after Enter, and script bases that are empty or hold several items.
- A big operator's body keeps what follows it outside the body after save and reopen.

## 3.1.8

- Standardize the product, executable and distribution display name as EqnEdit64.
- Bind published wheels and Web assets to exact qualified executable and source bytes.
- Validate final release notes before publication.

## 3.1.7

- Generate all release version displays from the package version and reject development labels in publication artifacts.

## 3.1.6 — unreleased

- Move native, Web and Python sources to the independent EqnEdit64 repository.
- Product-owned hosted CI, source privacy checks and installed-package integration.
- Preserve existing equation export and accepted clipboard/layout contracts.

## 3.1.5 — published

- Multiline and nested equation alignment improvements.
- Checked native OOXML math export and Python export helper.
- Native/Web clipboard regression coverage and editable Office math acceptance.
