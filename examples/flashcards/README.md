# Flashcard sample

Copy this directory to the SD card and open `index.md` in File Browser.
You can also put the whole directory in `/Study/` and open **Study** on Home.
The first visit to Study creates the folder if it is missing.
The index uses `kind=flashcards` to show the cards icon in Study and open an
overview with **Study** and **Browse Deck**. Remove that attribute to open this sample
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

With a valid clock, ratings are appended to `.fruit-cards.lesson-progress-v3.csv`
in the deck directory. The firmware also reads existing v2 ratings and due dates.
The first rating in the walkthrough uses `fruit-cards/main/101`
and `hard`. Return to Apple in **Browse Deck** and flip it to see **Last rating: Hard**.

**Study** shows counts for new, learning, and due cards. Ready learning cards
come first, then due cards and up to 10 new cards per deck per day. A study day
starts at 04:00 local time. **Learn more** adds five new cards to today's limit.
If a session crosses into a new study day, reopen the deck for the new day's
counts. If the device goes to sleep while waiting, reopening keeps the saved due time.
A new card rated **Again** returns after one minute; **Hard** or the first
**Good** returns after ten minutes. **Good** on a learning card and **Easy**
finish learning. **Again** on a review card starts a ten-minute relearning step.
The prior one-, three-, and seven-day intervals still apply to scheduled reviews
that receive **Hard**, **Good**, and **Easy** outside the short steps.

**Next** skips a card without saving a rating. Choose **Retry** to return to
skipped cards. **Browse Deck** shows cards in Markdown order, including future
cards and quizzes. With the clock unset, **Study** opens a practice session.
Practice ratings stay in that session.

Each vocabulary card has a `cp-front` and a `cp-back`. Put a `cp-example` block
inside the face where it should appear. This sample uses the older form with
`cp-example` directly inside `cp-card`, which puts the example on the back.
IPA is set in the card's `ipa` attribute. **Settings → Study → Flashcard IPA**
controls which faces show it. Each face can contain
text and one relative JPEG image path. Quiz blocks use four choices in A–D
order, an `answer` attribute, and an optional `cp-explanation`.
