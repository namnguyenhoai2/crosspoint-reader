# CrossStudy

CrossStudy là editor web dành cho tính năng Study. CrossStudy và Study được phát triển riêng trong dự án này. Firmware dùng CrossPoint Reader làm nền.

## Host tĩnh trên Cloudflare Pages

Study Editor dùng JavaScript thuần và Vite. Để deploy bằng **Direct Upload**, chạy `npm ci` và `npm run build` trong `tools/study-editor`, rồi tải thư mục `dist/` lên Cloudflare Pages. Nếu kết nối repo, đặt **Root directory** là `tools/study-editor`, **Build command** là `npm run build`, và **Build output directory** là `dist`. Dùng Node.js 22.12 trở lên cho bước build. Sau khi deploy, người dùng chỉ cần trình duyệt.

```text
index.html
src/
├── css/style.css
└── js/
    ├── app.js
    ├── format.js
    ├── library.js
    └── library-preferences.js
public/images/lucide/
├── icons.svg
└── LUCIDE-LICENSE.txt
```

Mở trang qua HTTPS, bấm **Choose Library Folder…** rồi chọn thư mục chứa các sách. Markdown, CSV và JPEG được xử lý trên máy người dùng.

- Với trình duyệt hỗ trợ quyền ghi vào thư mục, **Save File** ghi thẳng vào thư viện đã chọn. Editor nhớ thư mục và tệp đang mở trên trình duyệt và địa chỉ web đó. Nếu cần cấp lại quyền, bấm **Reconnect**. Trạng thái ẩn/hiện Library cũng được giữ khi tải lại trang.
- Trên trình duyệt dùng chế độ tải về, chọn một thư mục có sẵn hoặc bấm **Start a Temporary Library**. Dùng **Download File** cho từng tệp, rồi chép vào đúng đường dẫn mà editor hiển thị. Với sách mới, tải cả `index.md` và các tệp chương. Tải xuống trước khi đóng tab hoặc chọn thư viện khác.

## Chỉnh sửa và chép sách

1. Để mở sách có sẵn, chép cả thư mục sách vào thư viện và bấm **Refresh** hoặc chọn lại thư mục trong chế độ tải về. Có thể thử với bản sao của [sách tương tác](../../examples/interactive-book/) hoặc [bộ thẻ](../../examples/flashcards/).
2. Chọn sách và tệp cần sửa. Trong tệp **Cards**, chọn thẻ bằng **Jump to card** hoặc bằng các nút X3. Form bên trái đi theo mặt thẻ đang xem. Dùng **Save Card** để cập nhật thẻ đó trong tệp Markdown. Với các tệp khác hoặc bản nháp nhập CSV, dùng **Save File**.
3. Để thêm hoặc sửa chương, mở **Book Index**, rồi mở **Book Index settings**. Mở rồi lưu các tệp mới của chương để tạo chúng trên đĩa. Có thể sửa mục lục trực tiếp để liên kết một file quiz.
4. Khi hoàn tất, chép cả thư mục sách hoặc bộ thẻ vào `/Study/` trên thẻ SD. Mở **Study** trên thiết bị để kiểm tra bài đọc, ảnh và ôn thẻ.

Nút **Back / Forward** của trình duyệt đi qua các màn mục lục, menu chương và nội dung đã mở. Lật thẻ, chuyển thẻ và đổi zoom không thêm mục vào lịch sử.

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

## Chạy thử trên Windows

Nếu đã có Node.js và npm, nhấp đúp `start.bat` hoặc chạy trong PowerShell tại `tools/study-editor`:

```powershell
.\start.bat
```

Mở `http://127.0.0.1:4173` rồi chọn thư viện trong trình duyệt. Nhấn `Ctrl+C` trong cửa sổ máy chủ để dừng. Các hệ điều hành khác có thể chạy `npm ci` rồi `npm run dev`. Để phục vụ bản build tại cùng địa chỉ, dừng máy chủ phát triển rồi chạy `npm run build` và `npm run preview`.

## Kiểm tra trên máy tính

Bộ kiểm thử mã nguồn dùng Node.js.

```powershell
npm --prefix tools/study-editor test
```
