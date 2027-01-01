# CrossPoint Study Editor

Editor web chạy trên máy tính để tạo và chỉnh sửa sách Study và bộ thẻ CrossPoint.

## Chạy

Cần Node.js 22 trở lên. Trên Windows, chạy từ thư mục gốc của repo:

```powershell
npm --prefix tools/study-editor start
```

Mở `http://127.0.0.1:4173`, bấm **Choose Library Folder…** và chọn hoặc tạo thư mục chứa các sách. Bạn có thể đổi thư viện bằng nút này trong lúc ứng dụng đang chạy.

Bạn cũng có thể truyền đường dẫn khi khởi động. Dùng cách này trên macOS hoặc Linux.

```powershell
npm --prefix tools/study-editor start -- "C:\Users\<tên-của-bạn>\Documents\CrossPoint Study"
```

Có thể thêm số cổng sau đường dẫn thư viện. App chạy cục bộ và dùng các thư mục con có `index.md` làm sách. Dừng bằng Ctrl+C.

## Chỉnh sửa và chép sách

1. Để mở sách có sẵn, chép cả thư mục sách vào thư viện và bấm **Refresh**. Có thể thử với bản sao của [sách tương tác](../../examples/interactive-book/) hoặc [bộ thẻ](../../examples/flashcards/).
2. Chọn sách và tệp cần sửa. Dùng **Jump to card** để chọn khối Markdown của một thẻ. Bấm **Save File** để ghi xuống đĩa. Để làm việc trên bản sao, nhân bản thư mục trong File Explorer trước khi mở.
3. Để thêm chương, mở **Book Index**, dùng **Add Chapter** và lưu. Mở rồi lưu các tệp mới của chương để tạo chúng trên đĩa. Có thể sửa mục lục trực tiếp để liên kết một file quiz.
4. Khi hoàn tất, chép cả thư mục sách hoặc bộ thẻ vào `/Study/` trên thẻ SD. Mở **Study** trên thiết bị để kiểm tra bài đọc, ảnh và ôn thẻ.

## Nhập CSV

Mở tệp thẻ của chương hoặc bộ thẻ. Chọn CSV UTF-8, dấu phân cách và các cột cần nhập. File phải có hàng tiêu đề và cả hai mặt thẻ. Ví dụ:

```csv
id,front,back,ipa,example,image
apple,Apple,Quả táo,/ˈæpəl/,I eat an apple.,images/apple.jpg
banana,Banana,Quả chuối,,I eat a banana.,
```

- Có thể dùng dấu phẩy, dấu chấm phẩy hoặc tab. Bao ô có dấu phân cách hoặc xuống dòng bằng dấu ngoặc kép. Dùng hai dấu ngoặc kép liên tiếp để biểu diễn một dấu ngoặc kép trong ô.
- Cột `id` không bắt buộc. Để trống sẽ tạo ID mới. Dùng ID ổn định nếu bạn sẽ nhập lại CSV để cập nhật thẻ.
- ID đã tồn tại được bỏ qua mặc định. Bật **Update cards with matching IDs** để thay Markdown của hai mặt. Các trường IPA và ví dụ chỉ được chỉnh khi bạn ánh xạ cột tương ứng. Đưa nội dung và ảnh cần giữ vào hai mặt khi thay chúng.
- Nếu dùng cột `image`, đặt sẵn ảnh JPEG trong thư mục sách. Đường dẫn tính từ thư mục chứa `index.md`. Ảnh được thêm vào mặt sau.
- Bấm **Preview**, **Apply to Draft**, rồi **Save File**.

Editor hiển thị Markdown nguồn. Dùng thiết bị để kiểm tra cách firmware dàn trang và hiển thị thẻ.

## Chạy khi sửa mã

Trên Windows, vào `tools/study-editor` rồi chạy:

```powershell
npm run dev
```

Node.js tự khởi động lại server khi mã phía server thay đổi. Log hiện trong terminal và được ghi vào `study-editor.log` trong thư mục này. Sau khi server khởi động lại, chọn lại thư viện trong trình duyệt.

## Kiểm tra trên máy tính

```powershell
npm --prefix tools/study-editor test
```
