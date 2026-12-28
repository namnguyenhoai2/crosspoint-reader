<cp-section id="underline-comments">

# Gạch chân và chú thích HTML

Chữ thường, <u>chữ gạch chân</u>, rồi chữ thường.
**Đậm với <u>gạch chân</u> bên trong** và <u>gạch chân với *chữ nghiêng*</u>.
So sánh <u>gạch chân</u> với ~~gạch ngang~~.

<!-- Dòng chú thích này không xuất hiện. -->

Trước <!-- nội dung ẩn --> và sau chú thích nội dòng.

Bắt đầu <!-- mở chú thích nhiều dòng

<cp-pagebreak />
Đoạn này và thẻ ngắt trang ở trên đều nằm trong chú thích.
--> kết thúc trên cùng đoạn.

Các chuỗi trong code vẫn hiển thị: `<u>code</u>` và `<!-- code -->`.

```html
<!-- Chú thích này nằm trong ví dụ code. -->
<u>Chữ ở đây là code.</u>
```

## Gạch chân qua trang

<u>[01] Đọc câu mở đầu rồi chuyển sang dòng tiếp theo. [02] Giữ gạch chân sau khi xuống dòng. [03] So sánh với chữ thường ở trên. [04] Dấu gạch chạy bên dưới từng dòng của đoạn này. [05] Các mốc giúp kiểm tra nội dung ở đầu và cuối trang. [06] Nếu một mốc nằm sát lề phải, dòng tiếp theo vẫn thuộc cùng đoạn. [07] Bấm Next khi chữ chạm cuối trang. [08] Đọc tiếp câu đang dang dở. [09] Bấm Prev để trở lại trang vừa đọc. [10] Bấm Next và kiểm tra điểm nối. [11] Dấu gạch chân vẫn phải hiện. [12] Đây là cuối đoạn gạch chân.</u> Đây là chữ thường.

</cp-section>

<cp-card id="underline-card">

<cp-front>

<u>Banana</u><!-- Không hiện chú thích ở mặt trước. -->

</cp-front>

<cp-back>

<!-- Không hiện chú thích ở mặt sau. -->
<u>Quả chuối</u>

</cp-back>

</cp-card> <!-- Chú thích sau thẻ đóng. -->
