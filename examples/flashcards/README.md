# Flashcard sample

Copy this directory to the SD card and open `index.md` in File Browser.
You can also put the whole directory in `/Study/` and open **Study** on Home.
The first visit to Study creates the folder if it is missing.
The index uses `kind=flashcards` to show the cards icon in Study and offer
**Review Today** and **Browse Deck**. Remove that attribute to open this sample
on older firmware.
The deck uses the same interactive Markdown format as
[the sample lesson](../interactive-book/index.md). Choose **Browse Deck** for
the walkthrough below. The index points to `chapters/main.md`. Its image paths are
relative to the directory containing `index.md`.

- On Apple, press **Flip** or hold the next side button for 450 ms. Check the
  IPA, the image, and the example. Choose **Hard** to save the rating and
  advance to Banana.
- Card 5 asks you to name the fruit in the image. Its answer is **C**.
  Card 6 is a sentence question with answer **B**.
- Tap the side buttons to move between cards. Hold the previous side button
  to go back. Use **Question** to retry a quiz after seeing the answer.

With a valid clock, ratings are appended to `.fruit-cards.lesson-progress-v2.csv`
in the deck directory. It stores `card_id,rating,due_at`, with the due time in
Unix seconds. The first rating in the walkthrough uses `fruit-cards/main/101`
and `hard`. Return to Apple in **Browse Deck** and flip it to see **Last rating: Hard**.

**Review Today** orders due cards by their last rating (**Again**, **Hard**,
**Good**, then **Easy**) and shows the earliest due date first within each rating.
New cards follow in deck order. **Again** sends the card to the end of the
current session. **Next** skips a card without saving a rating. At the end,
choose **Retry** to return to skipped cards or to the last card rated **Again**.
After completing the main queue, choose **Review more** if you want to review
cards rated **Hard** that are still due in the future. **Hard**, **Good**, and **Easy** set the
next review for one, three, and seven days later. Quiz questions remain in
**Browse Deck**. A review started with the clock unset keeps ratings in that
session. If the clock becomes unavailable during a scheduled review, restore it
or reopen the deck to practice. This format starts a new history and leaves old
progress files untouched.

Each vocabulary card has a `cp-front` and a `cp-back`. Put a `cp-example` block
inside the face where it should appear. This sample uses the older form with
`cp-example` directly inside `cp-card`, which puts the example on the back.
IPA is set in the card's `ipa` attribute. **Settings → Study → Flashcard IPA**
controls which faces show it. Each face can contain
text and one relative JPEG image path. Quiz blocks use four choices in A–D
order, an `answer` attribute, and an optional `cp-explanation`.
