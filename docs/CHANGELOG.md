# Changelog

## Unreleased

- Web edition: a comment with a single brace, as in `x % {`, no longer leaves the preview as TeX source.

## 3.1.14

- TeX that the editor does not write itself keeps its content when it is opened: `array` with its column letters, `alignat`, `smallmatrix`, `dcases`, `rcases`, `\binom`, `\choose`, `\atop`, `\over`, `\substack`, `\stackrel`, `\xrightarrow` and its relatives, `\pmod`, `\cfrac[l]` and `\hspace`, `\kern`, `\mspace`. Row distances such as `\\[3pt]` are no longer read as text.
- Opening a file with commands the editor cannot keep, such as `\boxed`, `\phantom`, `\mathop` or `\label`, names them and says that saving removes them. Pasting names them in the status bar.
- Pasting mathematics around an `equation` environment keeps all of it. Words around the environment are still left out.
- Text that holds only a comment or a label no longer deletes the selection it is pasted over.
- Saving never touches a neighbouring `.eq~` file, and an unfinished save in a folder that takes no second file puts the old contents back, or names the copy it kept. A hidden file stays hidden.
- An equation nested beyond 200 levels is refused by every converter instead of losing its inner part, and thousands of `\sqrt` without braces no longer end the program.
- Control characters in a paste are dropped; they made SVG and PowerPoint output invalid. A brace in a `%` comment no longer counts as unclosed.
- Web edition: the TeX copy buttons say so when the browser gives no access to the clipboard.
- SVG pictures are as wide as their last letter; an italic `f` was cut at the edge. The Python helpers leave no temporary file when the text cannot be encoded.

## 3.1.13

- An apostrophe is a prime on the item before it, as in TeX: `x'_i` is `x_i^{\prime}`, and so is one typed on the canvas after a letter, a function name, a script, a fraction or a bracket. Backspace takes one prime at a time. `{'}` is a separate apostrophe. `f'(x)` keeps its spelling when saved.
- `x'` is copied to PowerPoint from the Windows edition with a superscript prime, as from the Web edition.
- A second script of the same kind, as in `x_i'^2_j`, is kept as `{}_{j}`. It was dropped to the baseline or replaced the first one.
- A script, an accent or a line added after a typed function name takes the whole name: `sin` with a superscript is `\sin^{2}`. It took the last letter only.
- `∯` and `∰` in a function name or a styled run are saved with standard TeX and amsmath only.

## 3.1.12

- A prime after a subscript, as in `x_i'`, is the superscript of the same base on the canvas and in PowerPoint. It was an ordinary apostrophe after the subscript.
- In PowerPoint, the inner operator of `\sum_i\sum_j x` holds the term after it. Its body was empty. The same holds for integrals, for a sum in parentheses and for functions such as `\sin\sum_i x`, in the Windows and the Web edition.
- `\mathord{\bigcup}`, `\mathord{\bigcap}`, `\mathord{\oiint}` and `\mathord{\oiiint}` can be copied to PowerPoint and keep their meaning after save and reopen.

## 3.1.11

- Ctrl+U inserts a sum. After Ctrl+K, `P` `N` `=` `~` `.` `U` and `Shift+U` insert ±, ∇, ≠, ≈, ⋅, ∪ and ∩. No existing key changed.
- Pressing Shift after Ctrl+T, Ctrl+K, Ctrl+G or Ctrl+B no longer cancels the shortcut, so `Shift+E`, capital Greek letters, `<` and `|` work as documented.
- The second key of such a shortcut no longer also types its own letter, as in Ctrl+T then `F` leaving an `f` in the fraction.
- A menu command, a file shortcut or a mouse click ends a half-typed shortcut, so it cannot act on the next key or in a new document.
- The F1 list names every shortcut, including the matrix, contour integral, vector arrow, dot and view keys it left out.

## 3.1.10

- A braced group with a script after a sum or an integral, as in `\sum{x}^2`, keeps its script. 3.1.9 turned the script into an ordinary character, also when it opened equations saved by 3.1.8.
- Superscripts, oversets and slashes the author filled by hand no longer reopen as the prime, frown/smile and slash-fraction templates.
- Apostrophes typed after a sum, an integral, a function name, text or a coloured or styled group stay separate characters after save and reopen.
- Nested `{}^a/{...}` input is read in time proportional to its length.
- Loading, pasting and reopening share one nesting limit, counted on the structure of the equation, so everything that is accepted can be saved and opened again.
- Bold digits and signs, as in `\mathbf{0}` and `\mathbf{=}`, stay bold after save and reopen, and bold `\%`, `\{` and the like are saved as valid TeX.
- A styled `^` or `~` no longer turns into the relations `\wedge` and `\sim` when saved, and a bold slash between scripts stays bold.
- Styled `±`, `×`, `÷`, accented letters, and `^` or `~` in a function name are saved as TeX that compiles; styled `∫`, `∑` and `ℝ` keep their style after reopening.
- Grouped sums and integrals keep their own bodies when the braces around them are not saved.
- Enter and Tab are refused when the added rows would nest an equation too deeply to be opened again.
- Enter beside a multi-line equation and Tab in its last column respect the limit of 99 rows and 99 columns.
- In PowerPoint, what follows a scripted sum or integral sign in braces, as in `{\sum}^2x`, stays outside the operator, as in the Web edition.
- Office output keeps a smile above its base and the slash of a slash fraction.
- Selecting inside `cases` by Ctrl-click or by dragging across cells takes the brace with the table.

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
