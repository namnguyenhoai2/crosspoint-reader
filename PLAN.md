# Kế hoạch Flashcards cho CrossPoint Reader

Tính năng dành cho fork trên nhánh `namnh-flashcard`. Người dùng chép bộ thẻ vào SD, học bằng phím cứng và tiếp tục ôn theo tiến trình đã lưu.

## Yêu cầu đã chốt

- Nhập bộ thẻ từ Anki `.apkg`, Excel/CSV và JSON hoặc Python.
- Mỗi mặt thẻ có thể chứa chữ, ảnh hoặc cả hai. Hỗ trợ ảnh ở cả mặt trước và mặt sau.
- Thẻ học từ sẽ có bốn mức đánh giá **Again**, **Hard**, **Good** và **Easy**.
- Thẻ trắc nghiệm dùng bốn phím mặt trước cho **A**, **B**, **C** và **D**. Mốc đầu chỉ hiện **Đúng** hoặc **Sai** và đáp án đúng, không tính điểm.
- Mở bộ thẻ từ mục **Flashcards** trên Home hoặc mở trực tiếp tệp bộ thẻ từ File Browser.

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
- Dùng ID ổn định cho bộ và từng thẻ. Đánh giá từ Markdown ghi vào `.<id-sách>.lesson-progress-v1.csv` cạnh tệp. Nhật ký của bộ cũ không được nhập.
- Đọc từng thẻ và ảnh đang hiển thị. Tận dụng `HalStorage`, bộ hiển thị và bộ giải mã ảnh hiện có. Chỉ thêm chỉ mục trên SD nếu đo được thời gian tìm thẻ cần cải thiện.

## Lịch ôn và khôi phục

- Lưu mức ôn và hạn ôn theo ID thẻ sau mỗi lần chấm. Ưu tiên thẻ đến hạn trước thẻ mới.
- Khi triển khai lịch ôn cho thẻ học từ, dùng bốn mức **Again**, **Hard**, **Good** và **Easy** để chọn thời điểm ôn lại. Chốt các khoảng ôn khi triển khai phần lưu tiến trình.
- Kiểm tra đồng hồ sau khi khởi động lại trên từng board mục tiêu trước khi chốt lịch theo ngày. Khi giờ hệ thống chưa hợp lệ, có thể ôn theo lượt trong phiên và giữ nguyên các hạn theo ngày đã lưu.
- Khi mở lại bộ thẻ, khôi phục tiến trình và chọn thẻ dựa trên lịch ôn đã lưu.

## Thứ tự triển khai

1. Dùng bộ Markdown mẫu có tiếng Việt và ảnh ở cả hai mặt. Mở tệp qua File Browser và dùng chung màn hình học. Mục Home là phần sẽ triển khai sau.
2. Thêm chuyển thẻ, lật mặt, đánh giá, ghi tiến trình và lịch ôn.
3. Hoàn thiện công cụ nhập trên máy tính cho cả ba nhóm nguồn. Thử với bộ thẻ mẫu của từng nguồn và xác nhận ảnh sau chuyển đổi.

## Kiểm chứng

- Mở cùng một bộ từ Home và File Browser, kiểm tra cả hai đường mở dùng chung tiến trình.
- Kiểm tra bấm và giữ phím cạnh, thao tác lật, bốn lựa chọn trắc nghiệm, ảnh thiếu và chữ tiếng Việt. Thử cả câu đúng, câu sai và xem đáp án trước khi chọn.
- Khởi động lại sau khi chấm, kiểm tra lịch ôn được giữ. Thử khi giờ chưa hợp lệ và khi ghi SD bị lỗi hoặc bị gián đoạn.
- Đo RAM đỉnh và thời gian chuyển thẻ với ảnh đã tối ưu trên thiết bị mục tiêu. Chạy kiểm tra firmware theo hướng dẫn repository và xác nhận thao tác trên thiết bị.

## Sách tương tác

Dùng Markdown UTF-8 để soạn bài. Dòng đầu `<!-- crosspoint-book version=1 id=... -->` nhận diện sách tương tác. Thẻ cấu trúc đứng riêng một dòng và dùng cặp mở, đóng. ID sách và ID mục giữ nguyên khi đổi tên, sửa nội dung hoặc sắp xếp lại. Mỗi ID mục là duy nhất trong sách. Ảnh JPEG dùng đường dẫn tương đối đến thư mục sách.

| Khối | Nội dung |
| --- | --- |
| `cp-section` | Kiến thức dạng Markdown. Firmware tự chia màn hình theo cỡ chữ và diện tích hiển thị. |
| `cp-card` | Một `cp-front` và một `cp-back`. Có thể thêm thuộc tính `ipa` và khối `cp-example`. Dùng màn hình học từ và chấm thẻ hiện có. |
| `cp-quiz` | Câu hỏi, bốn dòng lựa chọn A–D, thuộc tính `answer` và khối `cp-explanation` tùy chọn. |
| `cp-pagebreak` | Thẻ tự đóng, tùy chọn trong mục kiến thức để bắt đầu màn hình mới. |

- Hai nút cạnh đi qua từng màn hình trong mục kiến thức. Hết mục mới sang mục sau. Vị trí đọc tham chiếu ID mục và vị trí trong nội dung để có thể khôi phục khi đổi cỡ chữ.
- Khi đi tới thẻ học hoặc câu hỏi, hiện trực tiếp mặt thẻ hoặc câu hỏi. Prev và Next đi theo thứ tự sách. Chấm thẻ học thành công thì đi tiếp, và đánh giá dùng ID sách cùng ID thẻ.
- Câu hỏi hiện A–D khi đủ chỗ cho cả bốn lựa chọn. Sau khi trả lời, giữ kết quả đến khi người đọc tự chuyển mục hoặc thử lại.
- [Bài mẫu](examples/interactive-book/lesson.md) dùng để thử đọc qua nhiều màn hình, đi thẳng đến thẻ học và quiz, rồi quay lại đúng đoạn đọc bằng Prev. Bản thử giữ vị trí trong phiên đang mở sách. Lưu vị trí đọc qua lần mở sách tiếp theo là phần sẽ triển khai sau.
- Công cụ soạn sách trên PC sẽ kiểm tra cặp thẻ, ID trùng, ảnh thiếu và bốn lựa chọn. Có thể tái sử dụng bộ đọc XHTML của EPUB cho phần kiến thức sau khi chuyển đổi Markdown.
