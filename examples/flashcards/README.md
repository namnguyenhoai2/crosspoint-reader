# Flashcard sample

Copy this directory to the SD card and open `index.md` in File Browser.
You can also put the whole directory in `/Study/` and open **Study** on Home.
The first visit to Study creates the folder if it is missing.
The deck uses the same interactive Markdown format as
[the sample lesson](../interactive-book/index.md). The first card opens
immediately. The index points to `chapters/main.md`. Its image paths are
relative to the directory containing `index.md`.

- On Apple, press **Flip** or hold the next side button for 450 ms. Check the
  IPA, the image, and the example. Choose **Hard** to save the rating and
  advance to Banana.
- Card 5 asks you to name the fruit in the image. Its answer is **C**.
  Card 6 is a sentence question with answer **B**.
- Tap the side buttons to move between cards. Hold the previous side button
  to exit. Use **Question** to retry a quiz after seeing the answer.

Ratings are appended to `.fruit-cards.lesson-progress-v1.csv` in the deck
directory. The first rating in the walkthrough is `fruit-cards/main/101,hard`.
Ratings without a chapter ID are not used by this deck layout.
Return to Apple or reopen the deck, then flip Apple to see **Last rating: Hard**.
The deck starts at the first card each time you reopen it. Rating history
does not determine card order yet.

Each vocabulary card has a `cp-front` and a `cp-back`, and may have a
`cp-example` block. IPA is set in the card's `ipa` attribute. Settings →
Reader → Flashcard IPA controls which faces show it. Each face can contain
text and one relative JPEG image path. Quiz blocks use four choices in A–D
order, an `answer` attribute, and an optional `cp-explanation`.
