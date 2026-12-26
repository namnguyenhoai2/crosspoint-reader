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

- Dùng JSONL UTF-8 làm định dạng trên thiết bị. Mỗi bộ có một tệp `cards.jsonl` chứa các trường `id`, `front`, `back`, `frontImage` và `backImage`. Ảnh nằm cạnh tệp hoặc trong thư mục con và được tham chiếu bằng đường dẫn tương đối.
- Công cụ trên máy tính chuyển Excel/CSV, JSON và `.apkg` sang JSONL, đồng thời trích xuất và thu nhỏ ảnh. Người dùng Python cũng có thể xuất JSONL trực tiếp. Với Anki, quy định cách ánh xạ trường dữ liệu sang hai mặt và báo rõ thẻ hoặc ảnh không chuyển được.
- Dùng ID ổn định cho bộ và từng thẻ để giữ tiến trình khi đổi tên thư mục hoặc sắp xếp lại thẻ. Lưu tiến trình riêng trong `.crosspoint/flashcards/`, có phiên bản định dạng và cơ chế phục hồi khi ghi bị gián đoạn.
- Đọc từng thẻ và ảnh đang hiển thị. Tận dụng `HalStorage`, bộ hiển thị và bộ giải mã ảnh hiện có. Chỉ thêm chỉ mục trên SD nếu đo được thời gian tìm thẻ cần cải thiện.

## Lịch ôn và khôi phục

- Lưu mức ôn và hạn ôn theo ID thẻ sau mỗi lần chấm. Ưu tiên thẻ đến hạn trước thẻ mới.
- Khi triển khai lịch ôn cho thẻ học từ, dùng bốn mức **Again**, **Hard**, **Good** và **Easy** để chọn thời điểm ôn lại. Chốt các khoảng ôn khi triển khai phần lưu tiến trình.
- Kiểm tra đồng hồ sau khi khởi động lại trên từng board mục tiêu trước khi chốt lịch theo ngày. Khi giờ hệ thống chưa hợp lệ, có thể ôn theo lượt trong phiên và giữ nguyên các hạn theo ngày đã lưu.
- Khi mở lại bộ thẻ, khôi phục tiến trình và chọn thẻ dựa trên lịch ôn đã lưu.

## Thứ tự triển khai

1. Tạo bộ JSONL mẫu có tiếng Việt và ảnh ở cả hai mặt. Thêm mục Home, mở tệp qua File Browser và dùng chung màn hình học.
2. Thêm chuyển thẻ, lật mặt, đánh giá, ghi tiến trình và lịch ôn.
3. Hoàn thiện công cụ nhập trên máy tính cho cả ba nhóm nguồn. Thử với bộ thẻ mẫu của từng nguồn và xác nhận ảnh sau chuyển đổi.

## Kiểm chứng

- Mở cùng một bộ từ Home và File Browser, kiểm tra cả hai đường mở dùng chung tiến trình.
- Kiểm tra bấm và giữ phím cạnh, thao tác lật, bốn lựa chọn trắc nghiệm, ảnh thiếu và chữ tiếng Việt. Thử cả câu đúng, câu sai và xem đáp án trước khi chọn.
- Khởi động lại sau khi chấm, kiểm tra lịch ôn được giữ. Thử khi giờ chưa hợp lệ và khi ghi SD bị lỗi hoặc bị gián đoạn.
- Đo RAM đỉnh và thời gian chuyển thẻ với ảnh đã tối ưu trên thiết bị mục tiêu. Chạy kiểm tra firmware theo hướng dẫn repository và xác nhận thao tác trên thiết bị.
