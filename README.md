# AquaFeed – Hệ thống cho cá ăn và quản lý nước tự động

AquaFeed là hệ thống ứng dụng IoT và AI để điều khiển cho cá ăn, giám sát chất lượng nước và thực hiện thay nước tự động. Hệ thống sử dụng ESP32 chạy FreeRTOS trên Wokwi, Python Server xử lý mô hình AI và Dashboard để giám sát, điều khiển

## 1. Cài đặt

### Bước 1 – Cài Extension Wokwi

Trong VS Code, tìm và cài **Wokwi Simulator** sau đó kích hoạt giấy phép Wokwi theo hướng dẫn của Extension

### Bước 2 – Cài đặt thư viện Python

Mở Terminal trong VS Code tại thư mục gốc của dự án và chạy

```powershell
cd Server
python -m pip install -r requirements.txt
```

Khuyến khích sử dụng môi trường Python riêng nếu máy đã có nhiều thư viện từ các dự án khác

## 2. Khởi động hệ thống

Sau khi hoàn thành cài đặt thi thực hiện lần lượt các bước dưới đây mỗi khi sử dụng

### Bước 1 – Chạy Python Server

Mở Terminal tại thư mục `Server` và chạy

```powershell
python HTTP.py
```

Nếu Terminal đang ở thư mục gốc `AquaFish` thì chạy `cd Server` trước. Khi Server khởi tạo thành công, Terminal sẽ hiển thị địa chỉ Dashboard

```text
Dashboard: http://localhost:8000
```

Giữ Terminal hoạt động trong suốt quá trình sử dụng

### Bước 2 – Chạy mô phỏng ESP32

Trong VS Code, nhấn `F1` hoặc `Ctrl + Shift + P`, tìm và chọn

```text
Wokwi: Start Simulator
```

Wokwi sử dụng `diagram.json`, `wokwi.toml`, Firmware và Custom Chip đã được biên dịch sẵn. Người dùng không cần Build lại chương trình ESP32

### Bước 3 – Mở Dashboard

Truy cập **[http://localhost:8000](http://localhost:8000)** bằng trình duyệt

Khi ESP32 kết nối với Python Server thành công, Dashboard sẽ hiển thị trạng thái "Đã kết nối ESP32" và cập nhật dữ liệu cảm biến

## 3. Hướng dẫn sử dụng

| Chức năng | Thao tác |
| --- | --- |
| Giám sát hệ thống | Theo dõi mức thức ăn, mực nước, độ đục, độ mở Servo và trạng thái hoạt động trên Dashboard |
| Cho ăn thủ công | Bật hoặc tắt chức năng cho ăn thủ công |
| Cho ăn tự động | Chọn Buổi 1 hoặc Buổi 2, nhấn **Bật video / âm thanh**, sau đó nhấn **Cho ăn tự động** để bắt đầu phiên AI |
| Thay nước | Bật chức năng thay nước trên Dashboard hoặc sử dụng nút nhấn tương ứng trên Wokwi |
| Mô phỏng cảm biến | Điều chỉnh khoảng cách trên cảm biến siêu âm và giá trị độ đục trên Custom Chip để kiểm thử |
| Cài đặt | Thay đổi ngưỡng cảm biến, thời gian dừng AUTO, lượng thức ăn tối đa và độ mở Servo thủ công |
| Lịch sử cho ăn | Theo dõi các bữa ăn tự động đã được ghi nhận trên Dashboard |

## 4. Cấu trúc dự án

```text
AquaFish/
├── bin/  # FFmpeg và FFprobe cho Windows
├── Chips/ # Custom Chip cảm biến độ đục
├── Firmware/esp32dev/ # Firmware đã biên dịch
│   ├── firmware.bin
│   └── firmware.elf
├── include/ # Header ESP32
├── src/  # Source code ESP32
├── Server/
│   ├── dataset/ # Video và âm thanh đầu vào cho demo
│   ├── AI.py
│   ├── HTTP.py
│   ├── model.py
│   ├── database.py
│   ├── dashboard.html
│   ├── best.pt                
│   ├── requirements.txt
│   └── .env                
├── diagram.json
├── platformio.ini
├── wokwi.toml
└── README.md
```

