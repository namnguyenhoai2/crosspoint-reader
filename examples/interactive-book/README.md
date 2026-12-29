# Interactive book sample

Copy the directory to the SD card and open `index.md` from File Browser.
For quick access, open **Study** on Home to create `/Study/`, then copy the
whole book directory there and reopen Study. It lists book titles from
each direct child folder's index. Study checks up to 256 directory entries and
lists up to 64 books per scan.
The index lists Common fruits, Tropical fruits, Thử danh sách và trích dẫn,
Thử hiển thị code, Thử ảnh và mô tả, and Thử gạch chân và chú thích.
Other Markdown files still open in the regular reader when opened directly.

1. Select Common fruits, then choose **Read chapter**. Tap the side buttons
   or press Prev or Next to move between reading screens.
2. Return to the Common fruits menu and choose **Flashcards**. Flip and rate
   Apple, then use Next and Prev to move between Apple and Banana. With a valid
   clock, Apple's rating is in
   `.english-fruits.lesson-progress-v4.csv` under
   `english-fruits/common-fruits/apple-meaning`.
3. Press **Back** to return to the Common fruits menu and choose **Quiz**. Choose C for the
   banana question. Press **Back** to return to the Common fruits menu. The banana
   image on the question is the same file used by the chapter.
4. Press **Back** to return to the chapter list and open Tropical fruits. It opens
   the reading screen directly because it has no separate flashcard or quiz file.

## Study settings

In **Settings → Study**, **Content Font Size** changes chapter text, card
paragraphs, examples, and quiz text. Choose 12, 14, or 16 on X3 and X4.
Reduced-font builds offer sizes 12 and 14.
Size 12 uses the original Study fonts and supports the UI font fallback from
SD. Sizes 14 and 16 use the Noto Sans fonts built into the firmware, so
characters outside those fonts can be missing at the larger sizes.
The main term, IPA, and button labels keep their sizes.
**Flashcard IPA** selects which card faces show pronunciation.

## Study buttons

The table shows the four front button positions from left to right in portrait
on X3 and X4. List menus use the front button mapping in Settings.

| Screen | 1 | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| Read chapter | Back | | Prev | Next |
| Card front | Back | Flip | Prev | Next |
| Card rating | Again | Hard | Good | Easy |
| Card back after a rating is accepted and the card stays open | Back | Flip | Prev | Next |
| Quiz question | A | B | C | D |
| Quiz answer | Back | Question | Prev | Next |
| Study overview | Back | Browse Deck | Settings | Study or Learn more when only new cards beyond today's new-card limit remain and review slots are available |
| Study summary, empty session, or waiting for learning cards | Back | | | Learn more when the new-card limit has been reached, unseen cards remain, and review slots are available |
| Cards still to review | Back | | | Retry |
| Clock unset | Back | Browse Deck | Settings | Study |

Prev and Next appear when there is a previous or next item. Hold the previous
side button to go back from a chapter, card, or quiz, including when all four
front buttons are used for ratings or answers.

Study supports headings, text, and JPEG image lines. Start a list item with
`-`, `+`, `*`, or a number followed by `.` or `)`, then a space.
Indent the marker to nest the item. Wrapped rows align with the item's text.
Start a quoted line with `>`; repeat the marker for nested quotes. Each list
item and quoted line starts on its own display row. Use a line of three or
more matching `-`, `*`, or `_` markers for a horizontal rule.
Use matching backtick runs for inline code within a paragraph. A forced line
break ends the search for a closing backtick. In chapter reading, indent a
code block by four columns after a blank line, or open it with at least three
backticks or tildes. Close a fenced block with the same marker and at least
as many copies as the opening fence. Code uses the Study font and wraps on
screen without discarding spaces. Tabs inside code display as four spaces.
Each sample chapter has its own folder. In `index.md`, set `src` to the reading
file and optionally set `flashcards` and `quiz` to separate files. The `flashcards`
file contains `cp-card` blocks. For a book marked `kind=flashcards`, **Study**
uses that file for the chapter when declared, or uses `src` otherwise.
All of these paths and JPEG paths are relative to the directory containing `index.md`.
If a JPEG in `![description](path.jpg)` cannot be shown, Study shows up to
one line of its description. An empty description uses the image error message.
Use `*italic*`, `**bold**`, or `***bold italic***`. Underscores work the same way.
Use `~~old text~~` for strikethrough. A backslash before ASCII punctuation
displays the punctuation literally, as in `\*`, `\_`, and `\~`.
Use `<u>text</u>` to underline. HTML comments written as `<!-- note -->`
are hidden in Study text. Code blocks preserve these markers. Keep inline
code containing an HTML comment marker on one source line to show it literally.
Unmatched emphasis markers are displayed as text. Use simple emphasis pairs.
In chapter prose, a blank line starts a new paragraph. Adjacent source lines
within a paragraph are joined with a space. End a line with two spaces or an
unescaped backslash to force a line break. An emphasis or strikethrough pair
in the same paragraph stays styled across display lines and pages.
Chapter text is paginated, including long source lines. Study holds one joined
paragraph at a time, so the longest paragraph must fit in device memory. The number of chapters and the size of a card the device can open
depend on available memory. The display still shows a limited number of text lines on
each flashcard or quiz screen.

Within each card face, blank lines separate paragraphs. The first text
paragraph uses the large centered style. Later paragraphs and nested examples
are left-aligned. Each face can have one JPEG image and one nested
`<cp-example>` block. Text, image, and example appear in source order. A legacy
`<cp-example>` directly inside `<cp-card>` still appears centered at the end
of the back face and uses its one example slot.
IDs can contain up to 32 ASCII letters, digits, underscores or hyphens.
Reopening a chapter starts at its beginning.
