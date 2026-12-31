# Kế hoạch Flashcards cho CrossPoint Reader

## Tiếp tục từ đây

- Mẫu giao diện Study đã chốt cho X3 (528 × 792 px) nằm trong [study-x3-overview.svg](docs/design/study-x3-overview.svg).
- Ô thống kê tổng trên thư viện Study theo [mẫu hai hàng](docs/design/study-x3-library-two-rows.svg). Firmware đọc lịch sử của các bộ trong thư viện để cộng lượt chấm hôm nay và đếm các ngày liên tiếp có học. Cache RAM giữ kết quả trong ngày và đọc thêm phần nhật ký mới khi có thể.
- Màn [hoàn thành phiên học](docs/design/study-x3-session-complete.svg) hiển thị thẻ mới, lượt ôn, lượt chấm trong phiên và hạn mức đã dùng hôm nay. **Học thêm** xuất hiện khi tăng hạn mức có thể mở thêm thẻ.
- Nhánh `namnh-flashcard`. Đọc mục này và kiểm tra `git status --short` trước khi mở thêm file liên quan trực tiếp.
- Build `default` đã qua sau khi sửa cách khởi tạo `Rect` trong `HomeActivity.cpp`. Kết quả nằm trong `build-rect-utf8.log`. Khi cần build lại, gửi lệnh cho người dùng chạy theo `AGENTS.md`.
- Người dùng đã xác nhận thử thành công trên thiết bị với [bộ thẻ mẫu](examples/flashcards/index.md). Lật được thẻ có ảnh hai mặt và đọc lại được mức chấm đã lưu khi mở cùng bộ qua Study và File Browser.
- Người dùng đã xác nhận kiểm tra icon chồng thẻ, icon sách và mở lại hai mẫu qua Study và File Browser.
- Người dùng đã thử **Ôn hôm nay** trên thiết bị và xác nhận Review Today ưu tiên đúng thẻ, Again quay lại cuối phiên và Browse Deck vẫn theo thứ tự Markdown.
- Người dùng đã xác nhận cả ba mục **Đọc chương**, **Thẻ học** và **Bài trắc nghiệm** của chương Common fruits hoạt động trên thiết bị sau khi tách thành ba file. Ảnh phần giải thích quiz xác nhận chữ gạch ngang và chữ đậm nghiêng hiển thị đúng.
- Người dùng đã xác nhận ba icon của **Đọc chương**, **Thẻ học** và **Bài trắc nghiệm** hiển thị đúng trên thiết bị.
- **Học** hiển thị số thẻ mới, đang học và đến hạn. Đã đặt mặc định 20 thẻ mới và hạn mức chung 200 lượt học mới hoặc ôn mỗi ngày theo Anki. Lịch dài hạn hiện dùng 1/3/7 ngày.
- Bộ [26 thẻ chữ](examples/text-flashcards/index.md) dùng để thử mốc 20 thẻ mới. Settings → Study có mặc định chung. Cài đặt bộ thẻ có hai hạn mức riêng và **Đặt lại tiến trình**.
- Mặc định chung 20/200 lưu trong Settings JSON. Hạn mức cấp bộ lưu bằng dòng `@limit` trong tiến trình v4 và được ưu tiên trước mặc định Study. Hai mục **Chỉ hôm nay** đã được bỏ. Chọn **Dùng hạn mức kế thừa** để xóa ghi đè.
- Khi đạt hạn mức thẻ mới, các lượt ôn còn đủ điều kiện tiếp tục. Khi đạt hạn mức ôn chung, Study dừng cấp thẻ mới và lượt ôn cho đến khi tăng hạn mức. Các bước học ngắn đã bắt đầu trong ngày vẫn tiếp tục.
- Người dùng đã xác nhận kiểm tra menu hạn mức cấp bộ và **Đặt lại tiến trình**, ca **2 thẻ mới / 3 lượt ôn**, số lượt đã dùng khi mở lại, giá trị 0 và xóa ghi đè.
- Người dùng đã xác nhận bản sửa hộp chỉnh hạn mức cấp bộ hoạt động. Khi kế thừa, hộp chỉnh mở tại giá trị hiện tại trong **Settings → Study**. Khi có ghi đè, hộp chỉnh mở tại giá trị đã lưu. Thoát hoặc xác nhận nguyên giá trị giữ nguyên cài đặt. **0** là hạn mức hợp lệ và **Dùng hạn mức kế thừa** xóa ghi đè.
- Đã triển khai **Học thêm hôm nay** với hai loại hạn mức. Hộp số mở ở +5 thẻ mới hoặc +10 lượt ôn và chỉnh từng đơn vị. Tiếp theo cần build `default` và thử trên thiết bị việc mở lại trong ngày, dùng hết hai hạn mức và chuyển ngày học lúc 04:00.
- Đã kiểm tra đọc lại mức chấm qua Study và File Browser. Theo quyết định của người dùng, bỏ qua bài thử đối chiếu CSV khi chưa có giờ hợp lệ và khép lại mục này.
- Người dùng đã thử [Long Book](examples/long-book/index.md) thành công trên thiết bị với 17 chương, chương 17 trên 64 KiB và dòng dài qua nhiều trang.
- Người dùng đã xác nhận thử tiêu đề Markdown trong Study thành công, gồm hai mức khoảng cách và tiêu đề dài qua trang.
- Ảnh thiết bị xác nhận danh sách có số, không số và lồng nhau, trích dẫn lồng, cả ba đường phân cách và lề mục dài khi qua trang. Bước tiếp theo là code nội dòng và khối code.
- Ảnh thiết bị xác nhận code nội dòng, khối thụt lề và khối có hàng rào hiển thị ký tự nguyên văn, giữ khoảng trắng và nối dòng dài đủ đến `[16]`. Người dùng xác nhận Prev rồi Next giữ đúng điểm nối. Study giữ JPEG cục bộ và bỏ liên kết khỏi phạm vi.
- Ảnh thiết bị xác nhận JPEG hợp lệ hiển thị trong bài đọc và thẻ. Khi thiếu tệp, Study hiện mô tả nếu có và hiện thông báo chung nếu mô tả trống. Mặt sau thẻ cũng hiện đúng mô tả. Mục Markdown tiếp theo là bỏ qua chú thích HTML và hiển thị gạch chân `<u>`.
- Ảnh thiết bị xác nhận `<u>` kết hợp được với chữ đậm và nghiêng, giữ gạch chân từ `[01]` đến `[12]` qua trang và dừng đúng ở `</u>`. Chú thích nội dòng và nhiều dòng được ẩn trong bài đọc, còn dấu chú thích trong code mẫu vẫn hiện. Người dùng xác nhận Prev rồi Next, hai mặt thẻ và kiểm tra hồi quy Markdown cùng nội dung tương tác đều đạt.
- Đã thêm đậm, nghiêng và đậm nghiêng trong Study. Ảnh trên thiết bị xác nhận chữ đậm ở mục Apple, chữ nghiêng và đậm nghiêng ở mục Banana. Ảnh mặt sau thẻ Apple xác nhận chữ đậm và ví dụ đậm nghiêng. Ảnh quiz xác nhận câu hỏi in nghiêng và lựa chọn in đậm, và ảnh sau khi nạp bản sửa xác nhận chữ nghiêng đã thẳng đường chân chữ. Ảnh thử phân trang xác nhận đoạn vẫn đậm nghiêng đến số 100 và trở về chữ thường ở “Hết đoạn.” Còn kiểm tra số tại điểm nối trang khi lùi rồi tiến và định dạng trong phần giải thích quiz. Người dùng xác nhận gạch ngang và ký tự thoát hoạt động trên thiết bị. Đã triển khai đoạn văn và ngắt dòng cưỡng bức trong bài đọc. Ảnh mục Orange xác nhận dấu gạch chéo ngược cuối dòng buộc chữ xuống dòng trên thiết bị. Ảnh mục Orange cũng xác nhận nối hai dòng nguồn và ngắt bằng hai dấu cách cuối dòng. Ảnh đầu và cuối đoạn dài xác nhận nét gạch vẫn hiện đến số 100 và dừng ở “Hết đoạn.” Người dùng xác nhận điểm nối trang giữ đúng nội dung khi bấm Prev rồi Next.
- Cập nhật mục này khi dừng phiên với kết quả kiểm tra và bước tiếp theo cụ thể.

### Bản đồ source code

| Khi cần xem | Điểm vào |
| --- | --- |
| Study liệt kê và mở sách từ SD | [`StudyLibraryActivity.cpp`](src/activities/home/StudyLibraryActivity.cpp), `loadBooks()` và `activateIndex()` |
| File Browser nhận diện sách tương tác | [`FileBrowserActivity.cpp`](src/activities/home/FileBrowserActivity.cpp), chỗ gọi `InteractiveBookIndexActivity::isBook()` |
| Sách tương tác tạo màn hình thẻ | [`InteractiveBookActivity.cpp`](src/activities/util/InteractiveBookActivity.cpp), chỗ tạo `FlashcardActivity` |
| Thẻ đọc và ghi mức chấm | [`FlashcardActivity.cpp`](src/activities/util/FlashcardActivity.cpp), `startRatingSearch()` và `saveRating()` |

Tính năng dành cho fork trên nhánh `namnh-flashcard`. Người dùng chép bộ thẻ vào SD, học bằng phím cứng và tiếp tục ôn theo tiến trình đã lưu.

## Tên gọi thống nhất

| Tên gọi | Nghĩa |
| --- | --- |
| Sách Study | Sách có một hoặc nhiều chương, có thể kèm bài trắc nghiệm theo chương. |
| Bộ thẻ | Bộ thẻ học hai mặt. Có hai mục **Học** và **Duyệt bộ thẻ**. |
| Thẻ | Một mục học có mặt trước và mặt sau. Sau khi lật, chọn **mức chấm** Again, Hard, Good hoặc Easy để cập nhật lịch ôn. |
| Duyệt bộ thẻ | **Browse Deck**, xem các thẻ theo thứ tự Markdown. |
| Học | **Study**, ôn thẻ đến hạn rồi học thẻ mới. |
| Bài trắc nghiệm | **Quiz**, gồm các câu hỏi lựa chọn A–D. Kết quả từng câu là đúng hoặc sai. **Điểm quiz** là số câu đúng trên tổng số câu, nếu có tổng kết. |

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

- Markdown UTF-8 là định dạng duy nhất cho bộ thẻ và sách tương tác. Chi tiết thẻ cấu trúc ở mục Sách tương tác bên dưới. Study dùng JPEG cho ảnh và tham chiếu bằng đường dẫn tương đối.
- Công cụ trên máy tính có thể chuyển Excel/CSV, JSON và `.apkg` sang Markdown, đồng thời trích xuất, thu nhỏ và chuyển ảnh nguồn như PNG sang JPEG khi xuất sách. Đường dẫn trong Markdown trỏ đến tệp JPEG đã xuất. Người dùng Python cũng có thể xuất Markdown trực tiếp. Với Anki, quy định cách ánh xạ trường dữ liệu sang hai mặt và báo rõ thẻ hoặc ảnh không chuyển được.
- Dùng ID ổn định cho sách, chương và thẻ. Tiến trình mới ghi vào `.<id-sách>.lesson-progress-v4.csv`. Mỗi dòng lưu ID thẻ, mức chấm, hạn ôn, thời điểm chấm, trạng thái học và loại hạn mức đã dùng. Bản v4 bắt đầu tiến trình mới theo quyết định của người dùng.
- Đọc từng thẻ và ảnh đang hiển thị. Tận dụng `HalStorage`, bộ hiển thị và bộ giải mã ảnh hiện có. Chỉ thêm chỉ mục trên SD nếu đo được thời gian tìm thẻ cần cải thiện.

## Lịch ôn và khôi phục

- **Học** dành cho tài liệu `kind=flashcards`. Thẻ đến hạn được xếp theo mức chấm gần nhất `Again`, `Hard`, `Good`, `Easy`. Trong cùng mức, lấy thẻ có hạn ôn sớm hơn trước. Sau đó mở các thẻ chưa học theo thứ tự Markdown. Câu trắc nghiệm và thẻ chưa đến hạn vẫn mở được qua **Duyệt bộ thẻ**.
- [ ] Thử bộ 26 thẻ mới. Chấm Easy cho 20 thẻ đầu, mở lại và bấm **Học thêm**. Chỉnh +5 thành +3 và kiểm tra có thể học đến thẻ 23. Thử riêng hạn mức chung với bộ còn thẻ đến hạn và ca hết cả hai hạn mức. Kiểm tra mức cộng và số lượt đã dùng khi mở lại trong ngày, rồi mở lại sau 04:00 để kiểm tra hạn mức gốc.
- [ ] Đặt mặc định chung 20 và bộ này 15 rồi mở lại. Đặt bộ này bằng 0, rồi chọn **Dùng hạn mức kế thừa** để kiểm tra quay về 20.
- Ngày học bắt đầu lúc 04:00 theo giờ địa phương. **Again** ở thẻ đang học hẹn sau 1 phút. **Again** ở thẻ ôn bắt đầu học lại sau 10 phút. Bấm Next qua thẻ mà chưa chấm sẽ giữ nguyên tiến trình.
- Kiểm tra đồng hồ sau khi khởi động lại trên từng board mục tiêu trước khi chốt lịch theo ngày. Khi giờ hệ thống chưa hợp lệ, có thể ôn theo lượt trong phiên và giữ nguyên các hạn theo ngày đã lưu.
- Khi mở lại bộ thẻ, khôi phục tiến trình và chọn thẻ dựa trên lịch ôn đã lưu.

## Đối chiếu cách học với Anki Desktop 26.11

Lấy [Anki Desktop 26.11](https://github.com/ankitects/anki/releases/tag/26.11) làm bản tham chiếu. Mục tiêu là cùng bộ thẻ, trạng thái ban đầu, múi giờ, cấu hình và chuỗi đáp án thì cho cùng số đếm, nhóm thẻ được học, bước học và hạn ôn theo quy tắc của bản tham chiếu. Study dùng giao diện e-ink và phím của thiết bị. So sánh theo từng mốc để phân biệt phần đã khớp và phần còn khác.

### 1. Tùy chọn bộ thẻ và hạn mức theo ngày

- **Thẻ mới mỗi ngày** và **Thẻ ôn tối đa mỗi ngày** mặc định là **20 và 200**. Từng bộ có thể ghi đè mặc định Study. Giá trị 0 là một hạn mức hợp lệ. Kiểm tra đặt, giảm và xóa giá trị ghi đè. [Anki Deck Options](https://docs.ankiweb.net/manual/deck-options#daily-limits)
- Đếm theo ngày học và theo loại lượt chấm. Áp dụng quy tắc của Anki cho thẻ đang học hoặc học lại đã sang ngày khác, và tùy chọn cho phép thẻ mới vượt giới hạn ôn. Số đếm ở màn hình bộ thẻ phải khớp với những gì phiên thực sự có thể mở. [Anki Deck Options](https://docs.ankiweb.net/manual/deck-options#maximum-reviewsday)
- Thay mức cộng 5 cố định bằng thao tác chọn số thẻ mới hoặc số thẻ ôn muốn tăng riêng cho hôm nay. Giữ đường vào **Học thêm** trên màn hình bộ thẻ. Mở lại trong ngày phải giữ hạn mức và phần đã dùng. Ngày kế tiếp quay về hạn mức thường. [Anki Custom Study](https://docs.ankiweb.net/manual/filtered-decks#custom-study)
- Nghiệm thu bằng các ca **0 thẻ đến hạn nhưng còn thẻ mới**, **thẻ mới bằng 0**, **chạm giới hạn ôn**, **tăng riêng hạn mức ôn hoặc học mới**, **khởi động lại trong ngày** và **qua 04:00**. Dùng bộ có ít nhất 21 thẻ mới và 201 thẻ ôn đến hạn để kiểm tra ranh giới mặc định.

### 2. Hàng đợi và các bước học

- Thêm thứ tự **xen kẽ**, **thẻ mới trước** và **thẻ mới sau**. Preset mặc định dùng xen kẽ. Ưu tiên thẻ học trong ngày khi tới giờ, và dùng thứ tự hạn ôn của Anki cho thẻ ôn. Đối chiếu thứ tự chọn ở từng bước với bản 26.11. [Mặc định 26.11](https://github.com/ankitects/anki/blob/26.11/rslib/src/deckconfig/mod.rs#L35-L94)
- Lưu bước hiện tại của từng thẻ. Dùng bước mặc định **1 phút, 10 phút** cho học mới và **10 phút** cho học lại. Tính riêng cả bốn nút ở mỗi bước, kể cả `Hard` ở bước đầu và bước qua ngày. Hiện thời gian dự kiến bên cạnh nút chấm. Cho chỉnh **Learn Ahead** với mặc định **20 phút** để tiếp tục học khi chỉ còn thẻ đang chờ. [Bước học](https://docs.ankiweb.net/manual/deck-options#learning-steps) · [Learn Ahead](https://docs.ankiweb.net/manual/preferences#review)
- Nghiệm thu với một bộ chỉ có một thẻ, bộ trộn thẻ mới và thẻ ôn, thẻ đến hạn giữa phiên, và các ca `Again → Good → Good`, `Hard` lặp lại, `Easy` ở bước đầu, thoát giữa hai bước và học sát giờ đổi ngày.

### 3. Lịch ôn dài hạn và dữ liệu tiến trình

- Thay lịch cố định 1/3/7 bằng bộ lập lịch tương ứng khi Anki tắt FSRS. Đối chiếu khoảng ôn trước, độ dễ, ngày quá hạn, lần quên, giới hạn khoảng ôn và biến thiên ngày hẹn với 26.11. Bắt đầu bằng ca xác định rồi kiểm tra khoảng ngày hợp lệ ở các ca có ngẫu nhiên.
- Phiên bản hóa dữ liệu khi bộ lập lịch cần thêm trường. Mốc v4 bắt đầu tiến trình mới. Ghi rõ chính sách dữ liệu cho lần đổi định dạng tiếp theo. Thử mất điện khi ghi và tiếp tục học khi thẻ SD báo lỗi.
- Sau khi hàng đợi và lịch cơ bản khớp, làm chế độ **FSRS**. Đối chiếu phiên bản mô hình và bộ tham số với Anki 26.11, mức ghi nhớ mục tiêu và tùy chọn giữ hoặc tính lại hạn khi chuyển chế độ. Làm suy luận lịch ôn từ bộ tham số đã có trước. Đánh giá tối ưu tham số trên máy tính hoặc trên thiết bị dựa trên chi phí đo được, rồi dùng cùng lịch sử trả lời để kiểm tra kết quả với Anki. [FSRS trong Anki](https://docs.ankiweb.net/manual/deck-options#fsrs)

### 4. Các trường hợp học mở rộng

- Thêm quan hệ bộ cha/con và cách áp hạn mức khi học từ mỗi cấp. Xác định cách biểu diễn bộ con từ dữ liệu Study trước khi sửa định dạng. Thêm nhóm thẻ cùng ghi chú, ẩn đến ngày sau, tạm ngừng thẻ và hoàn tác lượt chấm. [Bộ con](https://docs.ankiweb.net/manual/deck-options#subdecks) · [Thao tác trong phiên](https://docs.ankiweb.net/manual/studying#editing-and-more)
- Đối chiếu các chế độ **ôn trước hạn**, **ôn thẻ vừa quên** và **xem trước thẻ mới**. Kiểm tra thẻ về đúng bộ gốc và hạn ôn chỉ thay đổi theo tùy chọn của phiên lọc. [Anki Filtered Decks](https://docs.ankiweb.net/manual/filtered-decks)

### Kiểm chứng theo từng mốc

- Dùng cùng dữ liệu, thời điểm chấm và preset trên Anki 26.11 và firmware. Ghi số đếm đầu phiên, thứ tự, các thời gian trên nút chấm, trạng thái và hạn sau từng câu. Lưu ca kiểm tra cùng kết quả tham chiếu để dùng lại khi sửa bộ lập lịch.
- Với dữ liệu v4, so sánh hạn ôn và số lượt đã dùng trước và sau khi mở lại. Trên X3/X4, đo thời gian mở bộ có lịch sử dài, RAM đỉnh và kích thước firmware. Người dùng chạy build và kiểm tra trên thiết bị theo hướng dẫn bàn giao.

## Thứ tự triển khai

1. Dùng bộ Markdown mẫu có tiếng Việt và ảnh ở cả hai mặt. Mở qua Study hoặc File Browser và dùng chung màn hình học. Study tạo `/Study/` khi mở lần đầu và liệt kê sách trong các thư mục con trực tiếp.
2. Thêm chuyển thẻ, lật mặt, đánh giá, ghi tiến trình và lịch ôn.
3. Hoàn thiện công cụ nhập trên máy tính cho cả ba nhóm nguồn. Thử với bộ thẻ mẫu của từng nguồn và xác nhận ảnh sau chuyển đổi.

## Định dạng Markdown trong Study

Giữ nguồn `.md` trong thư mục Study. Dùng [Markdown Basics](https://markdown.org/basics/) làm danh sách cú pháp mục tiêu và triển khai theo từng nhóm.

- Đã triển khai đậm, nghiêng và đậm nghiêng với `*` hoặc `_` cho bài đọc, mặt thẻ, ví dụ, câu hỏi, lựa chọn và giải thích trắc nghiệm. Cần xác nhận đo độ rộng, ngắt dòng và vẽ trên thiết bị.
- [x] Gạch ngang `~~` và ký tự thoát trước dấu câu ASCII. Người dùng xác nhận đã thử thành công trên thiết bị.
- [x] Đoạn văn, nối dòng nguồn và ngắt dòng cưỡng bức trong bài đọc. Đã xác nhận cả hai cách ngắt dòng và duyệt qua trang trên thiết bị.
- [x] Hiển thị tiêu đề cấp 1–6 bằng chữ đậm, cùng cỡ với thân bài. Hai cấp đầu có khoảng cách phía trên lớn hơn. Đã thử tiêu đề dài qua trang trên thiết bị.
- [x] Hiển thị danh sách có số và không số, kể cả lồng nhau, trích dẫn `>` và đường phân cách ngang. Ảnh thiết bị xác nhận dòng nối giữ lề phần chữ khi qua trang.
- [x] Hiển thị code nội dòng, khối code thụt lề và khối code có hàng rào. Ảnh thiết bị xác nhận giữ khoảng trắng và ký tự nguồn, tự xuống hàng và nối đúng nội dung qua trang.
- [x] Hiển thị ảnh JPEG cục bộ qua đường dẫn tương đối.
- [x] Hiển thị văn bản thay thế từ cú pháp ảnh khi JPEG bị thiếu hoặc không đọc được. Đã thử trường hợp thiếu tệp trên thiết bị.
- [x] Bỏ qua chú thích HTML trong nội dung và hiển thị `<u>…</u>` bằng gạch chân. Đã thử trong bài đọc và hai mặt thẻ trên thiết bị. Study dùng màu chữ mặc định.
- [x] Đã thử câu có nhiều kiểu chữ, tiếng Việt và phần định dạng kéo qua dòng hoặc trang. Đã kiểm tra lại `cp-card`, `cp-quiz`, `cp-pagebreak` và ảnh theo đường dẫn tương đối.

Bảng, danh sách tác vụ, chú thích chân trang và sơ đồ sẽ bàn sau mốc Basics.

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

<cp-chapter id="main" title="Fruits" src="chapters/main/read.md" flashcards="chapters/main/flashcards.md" quiz="chapters/main/quiz.md" />
```

| Thành phần | Quy ước |
| --- | --- |
| `index.md` | Có ID sách và các chương theo thứ tự đọc. Bộ `kind=flashcards` có mục Học. Sách một chương mở thẳng, sách nhiều chương hiện mục lục. |
| `cp-chapter` | Thẻ tự đóng với `id`, `title`, `src`, cùng `flashcards` và `quiz` tùy chọn. Chương có file riêng hiện mục Đọc chương, Thẻ học nếu có và Bài trắc nghiệm nếu có. Chương chỉ có `src` mở thẳng nội dung. |
| `chapters/<id>/` | Có thể gom `read.md`, `flashcards.md` và `quiz.md` trong thư mục chương. File `flashcards` chứa các khối `cp-card`. |
| `images/` | Ảnh JPEG dùng chung có thể đặt trong `images/shared/`. Ảnh riêng có thể nhóm theo ID chương. |

Đường dẫn `src`, `flashcards`, `quiz` và ảnh đều tính từ thư mục chứa `index.md`. Chương và quiz có thể dùng cùng đường dẫn `images/shared/banana.jpg`. Thẻ cấu trúc đứng riêng một dòng. ID sách, chương và mục giữ nguyên khi đổi tên hoặc sắp xếp lại. ID chương duy nhất trong sách. ID thẻ và câu hỏi duy nhất trong chương.

Header có thể thêm `kind` sau ID, ví dụ `<!-- crosspoint-book version=1 id=fruit-cards kind=flashcards -->`. Study dùng icon chồng thẻ cho `flashcards` và icon sách cho `book`, giá trị chưa biết hoặc khi thiếu `kind`. Firmware cũ chỉ đọc header không có `kind`.

| Khối | Nội dung |
| --- | --- |
| `cp-section` | Kiến thức dạng Markdown. Firmware tự chia màn hình theo cỡ chữ và diện tích hiển thị. |
| `cp-card` | Một `cp-front` và một `cp-back`. Có thể thêm thuộc tính `ipa`. Mỗi mặt có thể chứa một `cp-example` và một ảnh JPEG. Chữ, ảnh và ví dụ hiển thị theo thứ tự trong tệp. Ví dụ đặt trực tiếp trong `cp-card` vẫn xuất hiện cuối mặt sau. Dùng màn hình học từ và chấm thẻ hiện có. |
| `cp-quiz` | Câu hỏi, bốn dòng lựa chọn A–D, thuộc tính `answer` và khối `cp-explanation` tùy chọn. |
| `cp-pagebreak` | Thẻ tự đóng, tùy chọn trong mục kiến thức để bắt đầu màn hình mới. |

- Hai nút cạnh đi qua từng màn hình trong mục kiến thức. Hết mục mới sang mục sau. Vị trí đọc tham chiếu ID mục và vị trí trong nội dung để có thể khôi phục khi đổi cỡ chữ.
- Khi đi tới thẻ học hoặc câu hỏi, hiện trực tiếp mặt thẻ hoặc câu hỏi. Prev và Next đi theo thứ tự nội dung. Chấm thẻ học thành công thì đi tiếp.
- Câu hỏi hiện A–D khi đủ chỗ cho cả bốn lựa chọn. Sau khi trả lời, giữ kết quả đến khi người đọc tự chuyển mục hoặc thử lại.
- [Bộ thẻ mẫu](examples/flashcards/index.md) có một chương, chọn Học hoặc Duyệt bộ thẻ. Trong [sách mẫu](examples/interactive-book/index.md), chương Common fruits có bài đọc, file thẻ và quiz riêng, cùng ảnh JPEG dùng chung.
- Khi thoát bài trắc nghiệm hoặc file thẻ riêng, quay về menu chương. Mở lại phần đọc bắt đầu ở đầu chương. Lưu và khôi phục vị trí đọc là phần sẽ triển khai sau.
- Công cụ soạn sách trên PC sẽ kiểm tra cặp thẻ, ID trùng, ảnh thiếu và bốn lựa chọn. Có thể tái sử dụng bộ đọc XHTML của EPUB cho phần kiến thức sau khi chuyển đổi Markdown.
