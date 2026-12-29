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

With a valid clock, ratings are appended to `.fruit-cards.lesson-progress-v4.csv`
in the deck directory. This version starts a new study history.
The first rating in the walkthrough uses `fruit-cards/main/101`
and `hard`. Return to Apple in **Browse Deck** and flip it to see **Last rating: Hard**.

**Study** shows counts for new, learning, and due cards. Ready learning cards
come first, then due cards and up to 20 new cards per deck per day. New cards
share the 200-card daily review allowance, with slots reserved for due cards.
A study day starts at 04:00 local time. **Learn more** adds five to today's
new-card limit when space remains in the review allowance.
Change the shared defaults in **Settings → Study**. For a single deck, open
**Settings** on the deck overview or deck menu and choose a limit for **This deck**.
**Use inherited limit** clears the selected override. A value of zero
keeps the selected limit at zero.
**Reset progress** starts the deck over after confirmation and keeps its limits.
If no due or learning cards remain and you've used today's new-card limit, the
deck overview offers **Learn more** if there are unseen cards and review slots
are still available.
If a session crosses into a new study day, reopen the deck for the new day's
counts. If the device goes to sleep while waiting, reopening keeps the saved due time.
While waiting, Study shows how many learning cards remain and the approximate
time until the next one. If the next card is due on the next study day, the
estimate shows when to reopen the deck.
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
