# Interactive book sample

Copy the directory to the SD card and open `index.md` from File Browser.
For quick access, open **Study** on Home to create `/Study/`, then copy the
whole book directory there and reopen Study. It lists book titles from
each direct child folder's index. Study checks up to 256 directory entries and
lists up to 64 books per scan.
The index lists Common fruits and Tropical fruits. Other Markdown files
still open in the regular reader when opened directly.

1. Select Common fruits, then choose **Read chapter**. Tap the side buttons
   or press Prev or Next to move between reading screens.
2. Advance from the last vocabulary screen to open the flashcard directly.
   Press Prev to return to the last reading screen. Press Next again, flip
   the card, and rate it. The rating is in
   `.english-fruits.lesson-progress-v1.csv` under
   `english-fruits/common-fruits/apple-meaning`.
3. Exit to the Common fruits menu and choose **Quiz**. Choose C for the
   banana question. Exit to return to the Common fruits menu. The banana
   image on the question is the same file used by the chapter.
4. Exit to the chapter list and open Tropical fruits. It opens the reading
   screen directly because it has no separate quiz.

This prototype supports headings, text, list lines and JPEG image lines.
The index supports up to 16 chapters and 8 KiB of Markdown. Chapter, quiz,
and JPEG paths are relative to the directory containing `index.md`.
Simple emphasis markers are stripped from text. Use up to 32 KiB per chapter or quiz,
511 bytes per source line, and 1024 bytes per interactive block body.
IDs can contain up to 32 ASCII letters, digits, underscores or hyphens.
Reopening a chapter starts at its beginning.
