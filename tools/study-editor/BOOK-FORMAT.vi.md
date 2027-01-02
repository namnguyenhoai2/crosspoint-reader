# Tạo sách Study trong CrossStudy

Tài liệu này mô tả định dạng `crossstudy-book version=1` dùng trong CrossStudy và firmware Study của dự án.

Nếu sách đang dùng header `crosspoint-book`, đổi tên header ở dòng đầu của `index.md` thành `crossstudy-book`. Giữ nguyên `version`, ID và `kind`.

## Chọn loại sách

| Mục đích | Khai báo ở dòng đầu của `index.md` | Tệp của mỗi chương |
| --- | --- | --- |
| Kết hợp bài đọc, thẻ và câu hỏi | `kind=interactive` | `src` là bài đọc, `flashcards` là tệp thẻ, `quiz` là tệp câu hỏi. Cần ít nhất một trong ba. |
| Bộ flashcards riêng | `kind=flashcards` | `src` là tệp thẻ và bắt buộc. |
| Bộ quiz riêng có Quiz Overview | `kind=quiz` | Mỗi chương dùng `quiz`. Bỏ `src` và `flashcards`. |

Chọn **Interactive Book** nếu muốn thêm bài đọc hoặc quiz về sau. Sách thiếu thuộc tính `kind` vẫn mặc định là Interactive Book. Nếu có ghi `kind`, giá trị phải là `interactive`, `flashcards` hoặc `quiz`.

**Standalone Flashcards** dành cho bộ thẻ riêng. **Standalone Quiz** dành cho bộ câu hỏi riêng. Hộp thoại **Edit Chapter** hiển thị loại nội dung tương ứng.

## Tạo và lưu sách

1. Trong **Library**, bấm **Choose Library Folder…** và chọn thư mục chứa các thư mục sách.
2. Mở **Create Book or Deck** và nhập **Title**. **Folder ID** tự điền theo tiêu đề đến khi bạn sửa ô ID. Chọn **Interactive Book**, **Standalone Flashcards** hoặc **Standalone Quiz** rồi bấm **Create**.
3. Trong **Book Index**, dùng **Edit** cạnh tên chương để đổi tiêu đề, mở tệp hoặc thêm loại nội dung mà sách hỗ trợ. Với Interactive Book, dùng **+ Add Chapter** để tạo chương. Có thể tạo thêm chương cho bộ thẻ hoặc bộ quiz bằng cách thêm dòng `<cp-chapter ... />` và tệp tương ứng.
4. Bấm **Save** để lưu mục lục. Mở từng tệp đã liên kết và bấm **Save File** để lưu hoặc tạo tệp còn thiếu. Dùng **+ New Card** hoặc **+ New Question** để nhập từng mục, rồi bấm **Save Card** hoặc **Save Question**.
5. Khi dùng chế độ tải về, tải `index.md` và các tệp đã sửa rồi đặt đúng đường dẫn trong thư mục sách. Khi thêm ảnh, đặt JPEG trong thư mục sách hoặc dùng **Upload Image** nếu Library có quyền ghi.
6. Chép nguyên thư mục sách vào `/Study/` trên thẻ SD. Mở **Study** trên thiết bị để kiểm tra nội dung, ảnh, chuyển chương và chế độ ôn tập.

Trên thiết bị, sách mở ở danh sách chương kể cả khi chỉ có một chương. Các thao tác cho cả bộ nằm trong nhóm **Book**, và các mục chương nằm trong nhóm **Chapters**.

## Cấu trúc thư mục và mục lục

```text
ten-thu-vien/
└── ten-sach/
    ├── index.md
    ├── chapters/
    │   ├── read.md
    │   ├── flashcards.md
    │   └── quiz.md
    └── images/
        └── circle.jpg
```

- Lưu Markdown dưới dạng UTF-8. Đặt khai báo `crossstudy-book` ở dòng đầu. Dùng `# Tên sách` cho tiêu đề và một dòng `<cp-chapter ... />` cho mỗi chương. Thứ tự các dòng là thứ tự chương.
- ID sách, chương, thẻ và câu hỏi dùng từ 1 đến 32 ký tự ASCII gồm chữ cái, chữ số, dấu gạch ngang hoặc gạch dưới. Dùng ID sách riêng cho từng sách, ID chương riêng trong sách và ID mục riêng trong chương. Khi sửa sách đã dùng, giữ ID ổn định vì firmware dùng chúng để tra tiến độ.
- Đường dẫn tính từ thư mục gốc của sách, kể cả ảnh được chèn trong tệp ở `chapters/`. Dùng dấu `/`, tên tệp khớp với tệp trên đĩa và đường dẫn tương đối không chứa `.` hoặc `..` làm thành phần. Tệp chương dùng đuôi `.md` và không trỏ vào `index.md`. Các loại nội dung trong cùng chương trỏ tới tệp riêng.

### Mẫu Interactive Book

```md
<!-- crossstudy-book version=1 id=english-fruits kind=interactive -->

# English Fruits

<cp-chapter id="common" title="Common Fruits" src="chapters/read.md" flashcards="chapters/flashcards.md" quiz="chapters/quiz.md" />
```

Ví dụ, bỏ `src` nếu chương chỉ có Flashcards và Quiz. Trên firmware có hỗ trợ chương không có bài đọc, chương vẫn mở được từ mục lục.

### Mẫu Standalone Flashcards

```md
<!-- crossstudy-book version=1 id=english-shapes kind=flashcards -->

# English Shapes

<cp-chapter id="shapes" title="Basic Shapes" src="chapters/main.md" />
```

Với bộ nhiều chương, thêm một dòng `<cp-chapter ... />` và một tệp `src` riêng cho mỗi chương. Trong CrossStudy, chọn chương trong giả lập rồi mới mở thẻ.

### Mẫu Standalone Quiz

```md
<!-- crossstudy-book version=1 id=quiz-kien-thuc kind=quiz -->

# Quiz kiến thức

<cp-chapter id="tong-hop" title="Kiến thức tổng hợp" quiz="chapters/quiz.md" />
```

Trên firmware hỗ trợ `kind=quiz`, chọn **All chapters** hoặc một chương để mở **Quiz Overview** tương ứng. Khi **Rate after answering** là **Off**, bấm **Study** để làm câu hỏi theo thứ tự. Phiên này không chấm độ khó, không cập nhật lịch ôn và không tính vào giới hạn câu mới hay câu ôn trong ngày.

### Làm bài Test trên thiết bị

Giữ nút phải ở thân máy khi thấy nhãn đen **Hold: Test ▶**. Với bộ Quiz riêng, có thể bắt đầu từ **All chapters**, tên chương hoặc **Quiz Overview**. Với Interactive Book, giữ nút phải trên **All quizzes** để kiểm tra toàn bộ, hoặc bấm **Select** để mở danh sách các chương có quiz. Tên chương có quiz và mục **Quiz** trong menu chương cũng hỗ trợ Test.

Dùng **−** và **+** để chọn thời lượng từ **1 đến 60 phút**. Mặc định là **10 phút**. Bấm **Start** để bắt đầu. Đồng hồ cập nhật trên màn hình mỗi 10 giây và bài tự nộp đúng khi hết giờ.

Trong bài, dùng các nút **A–D** để chọn hoặc đổi đáp án, và nhấn ngắn nút bên trái hoặc bên phải để chuyển câu. Giữ nút phải để nộp sớm. Kết quả chỉ hiện điểm cùng số câu bỏ trống. Test không hiện đáp án, không cập nhật lịch ôn và không tính vào giới hạn hằng ngày.

## Mẫu nội dung

### Reading

Tệp bài đọc là Markdown. Dùng tiêu đề, đoạn văn, danh sách và ảnh JPEG. Đặt cú pháp ảnh trên dòng riêng.

```md
# Basic Shapes

A circle is round.

- Circle · Hình tròn
- Square · Hình vuông

![Hình minh họa hình tròn](images/circle.jpg)
```

### Flashcards

Mỗi thẻ cần `<cp-front>` và `<cp-back>`. Mỗi mặt có thể chứa văn bản, một ảnh JPEG hoặc cả hai. `ipa`, `pos` và khối `<cp-example>` là tùy chọn. Đặt ví dụ trong mặt muốn hiển thị và đặt các thẻ mở, đóng trên dòng riêng.

```md
<cp-card id="circle" ipa="/ˈsɜː.kəl/" pos="n.">
<cp-front>
Circle

![Hình tròn](images/circle.jpg)
</cp-front>
<cp-back>
Hình tròn

<cp-example>
We sat in a **circle**.

*Chúng tôi ngồi thành vòng tròn.*
</cp-example>
</cp-back>
</cp-card>
```

### Quiz

Mỗi câu cần câu hỏi, đúng bốn lựa chọn theo thứ tự `A` đến `D` và thuộc tính `answer` chứa chữ cái đáp án. Dùng cú pháp `- A. …` cho lựa chọn. Khối `<cp-explanation>` là tùy chọn.

```md
<cp-quiz id="q01" answer="C">
Hình nào có ba cạnh?

- A. Hình vuông
- B. Hình chữ nhật
- C. Hình tam giác
- D. Hình tròn

<cp-explanation>
Hình tam giác có ba cạnh.
</cp-explanation>
</cp-quiz>
```

## Chuyển bộ Flashcards sang Interactive Book

Áp dụng khi muốn thêm **Reading** hoặc **Quiz** vào bộ thẻ đang có.

1. Trong mục **`index.md`**, đổi `kind=flashcards` thành `kind=interactive` ở dòng đầu. Giữ nguyên ID sách.
2. Với từng chương, đổi liên kết tệp thẻ từ `src="chapters/main.md"` thành `flashcards="chapters/main.md"`, dùng đúng đường dẫn hiện có của chương. Giữ nguyên ID chương và nội dung tệp thẻ.
3. Bấm **Save**. Mở **Edit Chapter** và dùng **+ Add Reading** hoặc **+ Add Quiz**. Lưu mục lục và tệp mới, rồi kiểm tra sách trên thiết bị. Firmware sẽ mở sách theo menu chương của Interactive Book.

## Kiểm tra khi có lỗi

| Triệu chứng | Kiểm tra |
| --- | --- |
| Sách không có trong Library | Thư mục đã chọn phải chứa thư mục sách, và tệp `index.md` phải nằm ngay trong thư mục sách. Bấm **Refresh** sau khi chép tệp. |
| Báo **This file is missing** | So sánh đường dẫn trong `<cp-chapter>` với tệp thực tế. Nếu đang tạo tệp mới, mở tệp đó rồi bấm **Save File** hoặc **Download File**. |
| Bộ Flashcards hiện tên chương, chưa thấy thẻ | Chọn chương trong giả lập hoặc từ breadcrumb để mở tệp thẻ. |
| Không có **+ Add Reading** hoặc **+ Add Quiz** | Kiểm tra `kind`. Dùng Interactive Book để kết hợp nhiều loại nội dung. |
| Bộ chỉ có Quiz mở như sách thông thường | Kiểm tra `kind=quiz` và phiên bản firmware. CrossStudy hiển thị bản xem trước chương và câu hỏi. Kiểm tra **Quiz Overview** trên máy đọc. |
| Không hiện ảnh | Kiểm tra tệp JPEG và đường dẫn tính từ gốc sách, chẳng hạn `images/circle.jpg`. |
