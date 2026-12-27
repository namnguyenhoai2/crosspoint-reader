# Kế hoạch Flashcards cho CrossPoint Reader

## Tiếp tục từ đây

- Nhánh `namnh-flashcard`. Đọc mục này và kiểm tra `git status --short` trước khi mở thêm file liên quan trực tiếp.
- Build `default` đã qua sau khi sửa cách khởi tạo `Rect` trong `HomeActivity.cpp`. Kết quả nằm trong `build-rect-utf8.log`. Khi cần build lại, gửi lệnh cho người dùng chạy theo `AGENTS.md`.
- Bước tiếp theo là thử trên thiết bị với [bộ thẻ mẫu](examples/flashcards/index.md). Mở qua Study, lật thẻ có ảnh hai mặt, chấm một mức rồi mở lại cùng bộ qua File Browser để kiểm tra mức chấm đã lưu.
- Sau khi xác minh luồng hiện tại, chốt cách ưu tiên thẻ đến hạn khi mở bộ thẻ. Đề xuất giữ Prev/Next theo thứ tự Markdown. Hành vi này còn chờ quyết định.
- Cập nhật mục này khi dừng phiên với kết quả kiểm tra và bước tiếp theo cụ thể.

### Bản đồ source code

| Khi cần xem | Điểm vào |
| --- | --- |
| Study liệt kê và mở sách từ SD | [`StudyLibraryActivity.cpp`](src/activities/home/StudyLibraryActivity.cpp), `loadBooks()` và `activateIndex()` |
| File Browser nhận diện sách tương tác | [`FileBrowserActivity.cpp`](src/activities/home/FileBrowserActivity.cpp), chỗ gọi `InteractiveBookIndexActivity::isBook()` |
| Sách tương tác tạo màn hình thẻ | [`InteractiveBookActivity.cpp`](src/activities/util/InteractiveBookActivity.cpp), chỗ tạo `FlashcardActivity` |
| Thẻ đọc và ghi mức chấm | [`FlashcardActivity.cpp`](src/activities/util/FlashcardActivity.cpp), `startRatingSearch()` và `saveRating()` |

Tính năng dành cho fork trên nhánh `namnh-flashcard`. Người dùng chép bộ thẻ vào SD, học bằng phím cứng và tiếp tục ôn theo tiến trình đã lưu.

## Yêu cầu đã chốt

- Nhập bộ thẻ từ Anki `.apkg`, Excel/CSV và JSON hoặc Python.
- Mỗi mặt thẻ có thể chứa chữ, ảnh hoặc cả hai. Hỗ trợ ảnh ở cả mặt trước và mặt sau.
- Thẻ học từ sẽ có bốn mức đánh giá **Again**, **Hard**, **Good** và **Easy**.
- Thẻ trắc nghiệm dùng bốn phím mặt trước cho **A**, **B**, **C** và **D**. Mốc đầu chỉ hiện **Đúng** hoặc **Sai** và đáp án đúng, không tính điểm.
- Mở sách và bộ thẻ từ mục **Study** trên Home hoặc mở trực tiếp `index.md` từ File Browser.

## Thao tác học

| Phím | Hành động |
| --- | --- |
| Phím cạnh trái (`Up` trên giả lập) | Bấm rồi thả để về thẻ trước. Giữ để thoát bộ thẻ. |
| Phím cạnh phải (`Down` trên giả lập) | Bấm rồi thả để sang thẻ sau. Giữ để lật thẻ hoặc xem đáp án. |
| Bốn phím mặt trước | Chọn **A / B / C / D** khi hiện câu hỏi. Phần học từ sẽ dùng bốn phím này để chấm sau khi lật. |

Mỗi thẻ mới được mở ở mặt trước. Sau khi ghi đánh giá thành công, chuyển sang thẻ kế tiếp. Nếu SD báo lỗi ghi, giữ thẻ hiện tại và báo lỗi để người học thử lại. Xác nhận ánh xạ phím trên thiết bị mục tiêu trước khi chốt nhãn.

## Dữ liệu trên thẻ SD

- Markdown UTF-8 là định dạng duy nhất cho bộ thẻ và sách tương tác. Chi tiết thẻ cấu trúc ở mục Sách tương tác bên dưới. Ảnh JPEG được tham chiếu bằng đường dẫn tương đối.
- Công cụ trên máy tính có thể chuyển Excel/CSV, JSON và `.apkg` sang Markdown, đồng thời trích xuất và thu nhỏ ảnh. Người dùng Python cũng có thể xuất Markdown trực tiếp. Với Anki, quy định cách ánh xạ trường dữ liệu sang hai mặt và báo rõ thẻ hoặc ảnh không chuyển được.
- Dùng ID ổn định cho sách, chương và thẻ. Đánh giá theo cấu trúc mới dùng khóa `id-sách/id-chương/id-thẻ` trong `.<id-sách>.lesson-progress-v1.csv` ở thư mục gốc sách. Nhật ký JSONL cũ không được nhập.
- Đọc từng thẻ và ảnh đang hiển thị. Tận dụng `HalStorage`, bộ hiển thị và bộ giải mã ảnh hiện có. Chỉ thêm chỉ mục trên SD nếu đo được thời gian tìm thẻ cần cải thiện.

## Lịch ôn và khôi phục

- Lưu mức ôn và hạn ôn theo ID thẻ sau mỗi lần chấm. Ưu tiên thẻ đến hạn trước thẻ mới.
- Khi triển khai lịch ôn cho thẻ học từ, dùng bốn mức **Again**, **Hard**, **Good** và **Easy** để chọn thời điểm ôn lại. Chốt các khoảng ôn khi triển khai phần lưu tiến trình.
- Kiểm tra đồng hồ sau khi khởi động lại trên từng board mục tiêu trước khi chốt lịch theo ngày. Khi giờ hệ thống chưa hợp lệ, có thể ôn theo lượt trong phiên và giữ nguyên các hạn theo ngày đã lưu.
- Khi mở lại bộ thẻ, khôi phục tiến trình và chọn thẻ dựa trên lịch ôn đã lưu.

## Thứ tự triển khai

1. Dùng bộ Markdown mẫu có tiếng Việt và ảnh ở cả hai mặt. Mở qua Study hoặc File Browser và dùng chung màn hình học. Study tạo `/Study/` khi mở lần đầu và liệt kê sách trong các thư mục con trực tiếp.
2. Thêm chuyển thẻ, lật mặt, đánh giá, ghi tiến trình và lịch ôn.
3. Hoàn thiện công cụ nhập trên máy tính cho cả ba nhóm nguồn. Thử với bộ thẻ mẫu của từng nguồn và xác nhận ảnh sau chuyển đổi.

## Kiểm chứng

- Mở cùng một bộ từ Home và File Browser, kiểm tra cả hai đường mở dùng chung tiến trình.
- Kiểm tra bấm và giữ phím cạnh, thao tác lật, bốn lựa chọn trắc nghiệm, ảnh thiếu và chữ tiếng Việt. Thử cả câu đúng, câu sai và xem đáp án trước khi chọn.
- Khởi động lại sau khi chấm, kiểm tra lịch ôn được giữ. Thử khi giờ chưa hợp lệ và khi ghi SD bị lỗi hoặc bị gián đoạn.
- Đo RAM đỉnh và thời gian chuyển thẻ với ảnh đã tối ưu trên thiết bị mục tiêu. Chạy kiểm tra firmware theo hướng dẫn repository và xác nhận thao tác trên thiết bị.

## Sách tương tác

Dùng cùng một cấu trúc Markdown UTF-8 cho bộ flashcard, sách ngắn và sách nhiều chương. Người đọc mở `index.md`. Dòng đầu `<!-- crosspoint-book version=1 id=... -->` nhận diện sách. Bên dưới là tiêu đề sách và ít nhất một khai báo chương. Nội dung luôn nằm trong file chương riêng.

```markdown
<!-- crosspoint-book version=1 id=english-fruits -->

# English Fruits

<cp-chapter id="main" title="Fruits" src="chapters/main.md" quiz="quizzes/main.md" />
```

| Thành phần | Quy ước |
| --- | --- |
| `index.md` | Có ID sách và các chương theo thứ tự đọc. Một chương mở thẳng vào nội dung. Nhiều chương hiện mục lục để chọn. |
| `cp-chapter` | Thẻ tự đóng với `id`, `title`, `src` và `quiz` tùy chọn. Chương có `quiz` hiện màn chọn Đọc chương hoặc Quiz. Chương không có quiz riêng mở thẳng nội dung. |
| `chapters/` | Một file Markdown cho mỗi chương hoặc bộ thẻ. |
| `quizzes/` | Các file Markdown chứa câu hỏi riêng theo chương. |
| `images/` | Ảnh JPEG dùng chung có thể đặt trong `images/shared/`. Ảnh riêng có thể nhóm theo ID chương. |

Đường dẫn `src`, `quiz` và ảnh đều tính từ thư mục chứa `index.md`. Chương và quiz có thể dùng cùng đường dẫn `images/shared/banana.jpg`. Thẻ cấu trúc đứng riêng một dòng. ID sách, chương và mục giữ nguyên khi đổi tên hoặc sắp xếp lại. ID chương duy nhất trong sách. ID thẻ và câu hỏi duy nhất trong chương.

| Khối | Nội dung |
| --- | --- |
| `cp-section` | Kiến thức dạng Markdown. Firmware tự chia màn hình theo cỡ chữ và diện tích hiển thị. |
| `cp-card` | Một `cp-front` và một `cp-back`. Có thể thêm thuộc tính `ipa` và khối `cp-example`. Dùng màn hình học từ và chấm thẻ hiện có. |
| `cp-quiz` | Câu hỏi, bốn dòng lựa chọn A–D, thuộc tính `answer` và khối `cp-explanation` tùy chọn. |
| `cp-pagebreak` | Thẻ tự đóng, tùy chọn trong mục kiến thức để bắt đầu màn hình mới. |

- Hai nút cạnh đi qua từng màn hình trong mục kiến thức. Hết mục mới sang mục sau. Vị trí đọc tham chiếu ID mục và vị trí trong nội dung để có thể khôi phục khi đổi cỡ chữ.
- Khi đi tới thẻ học hoặc câu hỏi, hiện trực tiếp mặt thẻ hoặc câu hỏi. Prev và Next đi theo thứ tự nội dung. Chấm thẻ học thành công thì đi tiếp.
- Câu hỏi hiện A–D khi đủ chỗ cho cả bốn lựa chọn. Sau khi trả lời, giữ kết quả đến khi người đọc tự chuyển mục hoặc thử lại.
- [Bộ thẻ mẫu](examples/flashcards/index.md) có một chương và mở thẳng thẻ đầu. [Sách mẫu](examples/interactive-book/index.md) có hai chương, chỉ một chương có quiz riêng, và một ảnh dùng chung giữa bài đọc với quiz.
- Khi thoát quiz riêng, quay về màn chọn Đọc chương hoặc Quiz. Mở lại phần đọc bắt đầu ở đầu chương. Lưu và khôi phục vị trí đọc là phần sẽ triển khai sau.
- Công cụ soạn sách trên PC sẽ kiểm tra cặp thẻ, ID trùng, ảnh thiếu và bốn lựa chọn. Có thể tái sử dụng bộ đọc XHTML của EPUB cho phần kiến thức sau khi chuyển đổi Markdown.
