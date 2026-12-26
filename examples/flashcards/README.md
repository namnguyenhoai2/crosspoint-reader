# Flashcard sample

Copy this directory to the SD card. Open `cards.jsonl` in the CrossPoint file
browser. Tap the previous side button (Up in the emulator) to go back a card
or hold it for 450 ms to return to the browser. Tap the next side button
(Down in the emulator) to go forward or hold it for 450 ms to flip.
Reopening the deck starts at the first card.

The two groups of labels near the lower corners show the side button actions.
The front of a vocabulary card offers Exit, Flip, Prev, and Next from left
to right. Prev and Next appear only when there is a card in that direction.
On touch devices, the existing back swipe also returns to the browser.

Vocabulary cards can include an optional `ipa` string and a back-face
`example`. Settings → Reader → Flashcard IPA selects the sides that display IPA.
The default shows it only on the back. The first card (Apple) illustrates both fields.

The six-card deck covers fruit vocabulary, picture recall, and two quiz
questions. Open the first card and press OK to check the back image, IPA,
example, and rating buttons. Choose **Hard** to move to the next card and
record `101,hard`. Card 5 has an image question with answer **C**. Card 6 has
a sentence question with answer **B**.

On a device with four front buttons, hold the next side button to flip a vocabulary card, then choose
**Again**, **Hard**, **Good**, or **Easy** from left to right. Rating requires a
unique, stable numeric `id` between 0 and 4294967295. A successful write advances
to the next card if there is one. A failed write leaves the rating buttons active.
The device appends `id,rating` entries to `.flashcard-progress-v1.csv` beside
`cards.jsonl`. Repeated ratings add entries. The deck still opens at its first
card and the review schedule does not use this file yet.

Keep the filename `cards.jsonl`. Use UTF-8 with one JSON object per line, no
blank lines, and up to 1024 bytes per line before the newline. Each side can
use text, a JPEG image, or both. Image paths are relative to the deck file.
Keep text short enough to fit in four displayed lines per side.

For a multiple-choice card, add four strings in `choices` and use an
uppercase letter from A to D in `answer`. The optional `back` explains the
answer. Use the four front buttons from left to right to select A, B, C, or D.
Holding the next side button before choosing previews the answer without
marking it correct or incorrect. Both answer views offer Exit, Question,
Prev, and Next. Press Question or hold the next side button to go back to
the question and choose A–D again. This version gives feedback for each
question and keeps no score.
