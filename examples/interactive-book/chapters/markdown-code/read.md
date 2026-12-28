<cp-section id="markdown-code">

# Code trong Study

## Code nội dòng

`**đậm**`, `_nghiêng_`, `~~gạch~~` và `\*escape` giữ nguyên dấu. Từ **đậm** và _nghiêng_ bên ngoài vẫn có định dạng.

Cặp hai dấu backtick cho phép giữ một dấu bên trong: ``tên`giá trị``. Dấu backtick viết với ký tự thoát \` và dấu mở thiếu dấu đóng ` đều hiển thị nguyên văn.

Code này có ba dấu cách giữa hai từ: `táo   cam`. Mẫu **đậm có `**nguyên văn**` bên trong** kiểm tra định dạng trước và sau code.

## Khối thụt lề

    if (fruit == "apple") {
        print("  two spaces");

        print("**literal**");
    }

## Khối hàng rào

```text
# Đây là ký tự nguồn
> Không tạo trích dẫn
- Không tạo danh sách
---
<cp-pagebreak />
<cp-quiz id="printed-example">
  <cp-card id="printed-card">
![Không mở ảnh](images/shared/apple.jpg)
```

~~~text
bên trái    bên phải
trước tab	sau tab
`Dấu backtick được giữ bên trong hàng rào dấu ngã.`
~~~

````text
```
Hàng rào ngắn hơn vẫn là nội dung code.
````

## Dòng dài qua trang

```text
    [01] start  apple_orange=apple+orange;  [02] literal_markers=**__~~;  [03] quoted_value="apple    orange";  [04] brackets=[apple,orange];  [05] slash=\apple\orange;  [06] digits=0123456789;  [07] literal_tag=<cp-pagebreak />;  [08] expression=((apple+orange)*2);  [09] separator=apple---orange;  [10] long_identifier=apple_orange_banana_mango_pineapple_papaya_guava_watermelon_strawberry_blackberry_blueberry_raspberry;  [11] expression=apple_orange+orange_apple;  [12] literal_hash=###;  [13] example="this   keeps   spaces";  [14] comma_separated=apple,orange,banana;  [15] before_the_end=spacing    matters;  [16] end_of_code_line.
```

Dòng này trở về lề thân bài và vẫn hiển thị **chữ đậm**.

</cp-section>
