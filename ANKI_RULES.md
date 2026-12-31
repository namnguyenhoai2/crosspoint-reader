# Quy tắc hạn mức ngày của Anki

Anki có hai hạn mức ngày cho mỗi bộ thẻ. **New Cards/Day** giới hạn số thẻ được học lần đầu. **Maximum Reviews/Day** giới hạn số thẻ ôn và mặc định cũng áp dụng cho thẻ mới. [Anki Manual — Daily Limits](https://docs.ankiweb.net/manual/deck-options#daily-limits)

| Thẻ được chấm | Suất thẻ mới | Suất ôn theo mặc định |
| --- | ---: | ---: |
| Thẻ mới được chấm lần đầu | 1 | 1 |
| Thẻ đến hạn ôn | 0 | 1 |
| Thẻ quay lại ở bước học hoặc học lại trong cùng ngày | 0 | 0 |
| Thẻ có bước học hoặc học lại được xếp sang ngày khác | 0 | 1 vào ngày thực hiện bước đó |

Nếu bật **New Cards Ignore Review Limit**, Anki vẫn có thể cấp thẻ mới sau khi đã hết hạn mức ôn. Hạn mức thẻ mới vẫn áp dụng. [Anki Manual — New Cards Ignore Review Limit](https://docs.ankiweb.net/manual/deck-options#new-cards-ignore-review-limit)

**Today only** cho phép đặt hạn mức riêng cho bộ thẻ trong ngày hiện tại. Sang ngày học mới, Anki dùng lại hạn mức thường của bộ thẻ hoặc của cấu hình chung. [Anki Manual — Per-Deck Daily Limits](https://docs.ankiweb.net/manual/deck-options#per-deck-daily-limits)

## Cách đọc các số trong Study

Ví dụ, bạn học hai thẻ mới và chấm lại một trong hai thẻ ở bước **Learning** trong cùng ngày.

- **Thẻ mới đã dùng 2/2** nghĩa là đã dùng cả hai suất thẻ mới.
- **Suất học và ôn đã dùng 2/200** nghĩa là hai thẻ mới đã dùng hai suất chung.
- **Số lần chấm hôm nay 3** gồm hai lần chấm đầu tiên và một lần chấm lại.

Ba số **New / Learning / Due** trong khung **Today** hiển thị hàng đợi còn lại. Hai tỷ lệ hạn mức hiển thị số suất đã dùng và hạn mức của ngày học.
