# Interactive book sample

Copy the directory to the SD card and open `lesson.md` from File Browser.
The header on the first line identifies the interactive format. Other Markdown
files still open in the regular reader.

1. Read the vocabulary section. Tap the side buttons or press Prev or Next
   to move between screens.
2. Advance from the last vocabulary screen to open the flashcard directly.
   Press Prev to return to the last reading screen. Press Next again, flip
   the card, and rate it. After saving the rating, the quiz opens directly.
   The rating is in `.english-fruits.lesson-progress-v1.csv`.
3. Choose C for the banana question. The result stays visible until you
   navigate away or press Question to try again. Press Prev or tap the
   previous side button to return to the flashcard. Exit closes the book.

This prototype supports headings, text, list lines and JPEG image lines.
Simple emphasis markers are stripped from text. Use up to 32 KiB per lesson,
511 bytes per source line, and 1024 bytes per interactive block body.
IDs can contain up to 32 ASCII letters, digits, underscores or hyphens.
The reading position is kept while the book remains open. Reopening the
book starts at the beginning.
