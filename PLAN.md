# Kế hoạch Flashcards cho CrossPoint Reader

Tính năng dành cho fork trên nhánh `namnh-flashcard`. Người dùng chép bộ thẻ vào SD, học bằng phím cứng và tiếp tục ôn theo tiến trình đã lưu.

## Yêu cầu đã chốt

- Nhập bộ thẻ từ Anki `.apkg`, Excel/CSV và JSON hoặc Python.
- Mỗi mặt thẻ có thể chứa chữ, ảnh hoặc cả hai. Hỗ trợ ảnh ở cả mặt trước và mặt sau.
- Phiên bản đầu có hai mức đánh giá **Khó** và **Dễ**.
- Mở bộ thẻ từ mục **Flashcards** trên Home hoặc mở trực tiếp tệp bộ thẻ từ File Browser.

## Thao tác học

| Phím | Hành động |
| --- | --- |
| Phím cạnh | Chuyển thẻ trước hoặc sau. Tiến trình chỉ thay đổi khi chấm thẻ. |
| Confirm | Lật giữa mặt trước và mặt sau. |
| Hai phím dưới dùng để chấm | **Khó** và **Dễ**, chỉ có hiệu lực khi hiện mặt sau. |
| Back | Thoát về màn hình trước. |

Mỗi thẻ mới được mở ở mặt trước. Sau khi ghi đánh giá thành công, chuyển sang thẻ kế tiếp. Nếu SD báo lỗi ghi, giữ thẻ hiện tại và báo lỗi để người học thử lại. Xác nhận ánh xạ phím trên thiết bị mục tiêu trước khi chốt nhãn.

## Dữ liệu trên thẻ SD

- Dùng JSONL UTF-8 làm định dạng trên thiết bị. Mỗi bộ có một tệp `cards.jsonl` chứa các trường `id`, `front`, `back`, `frontImage` và `backImage`. Ảnh nằm cạnh tệp hoặc trong thư mục con và được tham chiếu bằng đường dẫn tương đối.
- Công cụ trên máy tính chuyển Excel/CSV, JSON và `.apkg` sang JSONL, đồng thời trích xuất và thu nhỏ ảnh. Người dùng Python cũng có thể xuất JSONL trực tiếp. Với Anki, quy định cách ánh xạ trường dữ liệu sang hai mặt và báo rõ thẻ hoặc ảnh không chuyển được.
- Dùng ID ổn định cho bộ và từng thẻ để giữ tiến trình khi đổi tên thư mục hoặc sắp xếp lại thẻ. Lưu tiến trình riêng trong `.crosspoint/flashcards/`, có phiên bản định dạng và cơ chế phục hồi khi ghi bị gián đoạn.
- Đọc từng thẻ và ảnh đang hiển thị. Tận dụng `HalStorage`, bộ hiển thị và bộ giải mã ảnh hiện có. Chỉ thêm chỉ mục trên SD nếu đo được thời gian tìm thẻ cần cải thiện.

## Lịch ôn và khôi phục

- Lưu mức ôn và hạn ôn theo ID thẻ sau mỗi lần chấm. Ưu tiên thẻ đến hạn trước thẻ mới.
- Bắt đầu bằng lịch hai mức. **Dễ** tăng dần khoảng ôn, ví dụ 1, 3, 7, 14 và 30 ngày. **Khó** hạ mức và đưa thẻ trở lại sớm hơn. Các mốc này là đề xuất để thử trên thiết bị.
- Kiểm tra đồng hồ sau khi khởi động lại trên từng board mục tiêu trước khi chốt lịch theo ngày. Khi giờ hệ thống chưa hợp lệ, có thể ôn theo lượt trong phiên và giữ nguyên các hạn theo ngày đã lưu.
- Khi mở lại bộ thẻ, khôi phục tiến trình và chọn thẻ dựa trên lịch ôn đã lưu.

## Thứ tự triển khai

1. Tạo bộ JSONL mẫu có tiếng Việt và ảnh ở cả hai mặt. Thêm mục Home, mở tệp qua File Browser và dùng chung màn hình học.
2. Thêm chuyển thẻ, lật mặt, đánh giá, ghi tiến trình và lịch ôn.
3. Hoàn thiện công cụ nhập trên máy tính cho cả ba nhóm nguồn. Thử với bộ thẻ mẫu của từng nguồn và xác nhận ảnh sau chuyển đổi.

## Kiểm chứng

- Mở cùng một bộ từ Home và File Browser, kiểm tra cả hai đường mở dùng chung tiến trình.
- Kiểm tra phím cạnh, thao tác lật, chấm hai mức, ảnh thiếu và thẻ chứa chữ tiếng Việt. Xác nhận thao tác chuyển thẻ không ghi kết quả ôn.
- Khởi động lại sau khi chấm, kiểm tra lịch ôn được giữ. Thử khi giờ chưa hợp lệ và khi ghi SD bị lỗi hoặc bị gián đoạn.
- Đo RAM đỉnh và thời gian chuyển thẻ với ảnh đã tối ưu trên thiết bị mục tiêu. Chạy kiểm tra firmware theo hướng dẫn repository và xác nhận thao tác trên thiết bị.
