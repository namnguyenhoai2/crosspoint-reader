# Flashcard sample

Copy this directory to the SD card. Open `cards.jsonl` in the CrossPoint file
browser. Tap the previous side button (Up in the emulator) to go back a card
or hold it for one second to return to the browser. Tap the next side button
(Down in the emulator) to go forward or hold it for one second to flip.
Reopening the deck starts at the first card.

The two groups of labels near the lower corners show the side button actions.
The front of a vocabulary card also offers Exit and Flip on the first two
front buttons. The other two front buttons have no action there.
On touch devices, the existing back swipe also returns to the browser.

Vocabulary cards can include an optional `ipa` string and a back-face
`example`. Settings → Reader → Flashcard IPA selects the sides that display IPA.
The default shows it only on the back. Card 7 illustrates both fields.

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
The answer stays visible until you change cards or exit. Holding the next side
button before choosing previews the answer without marking it correct or
incorrect. This version gives feedback for each question and keeps no score.
