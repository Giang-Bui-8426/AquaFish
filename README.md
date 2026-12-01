# AquaFeed – Hệ thống cho cá ăn và quản lý nước tự động

AquaFeed là hệ thống ứng dụng IoT và AI để điều khiển cho cá ăn, giám sát chất lượng nước và thực hiện thay nước tự động. Hệ thống sử dụng ESP32 chạy FreeRTOS trên Wokwi, Python Server xử lý mô hình AI và Dashboard để giám sát, điều khiển

## 1. Yêu cầu môi trường

- Windows 64-bit
- [Git](https://git-scm.com/downloads)
- [Python 3.13](https://www.python.org/downloads/) (phiên bản sử dụng trong môi trường phát triển)
- [Visual Studio Code](https://code.visualstudio.com/)
- Extension [Wokwi Simulator](https://marketplace.visualstudio.com/items?itemName=Wokwi.wokwi-vscode) và giấy phép Wokwi hợp lệ
- Kết nối Internet để tải dự án, cài thư viện và sử dụng Wokwi

Không cần cài PlatformIO, Docker, ngrok hoặc FFmpeg riêng nếu chỉ sử dụng bản demo và các file đã được cung cấp đầy đủ trong repository

## 2. Cài đặt lần đầu

### Bước 1 – Clone dự án từ GitHub

Tại trang GitHub của dự án, chọn **Code → HTTPS** và sao chép đường dẫn repository. Mở Terminal hoặc PowerShell tại thư mục muốn lưu dự án và chạy

```powershell
git clone <URL-repository> AquaFish
cd AquaFish
code .
```

Thay `<URL-repository>` bằng đường dẫn HTTPS vừa sao chép. Nếu lệnh `code .` không hoạt động, mở VS Code và chọn **File → Open Folder → AquaFish**

Nếu đã clone dự án trước đó thì chỉ cần cập nhật bằng `git pull` tại thư mục gốc. Nếu repository sử dụng Git LFS, cần cài [Git LFS](https://git-lfs.com/) và chạy `git lfs pull` để tải đầy đủ các file lớn

### Bước 2 – Cài Extension Wokwi

Trong VS Code, nhấn `Ctrl + Shift + X`, tìm và cài **Wokwi Simulator**, sau đó kích hoạt giấy phép Wokwi theo hướng dẫn của Extension

### Bước 3 – Cài đặt thư viện Python

Mở Terminal trong VS Code tại thư mục gốc của dự án và chạy

```powershell
python --version
cd Server
python -m pip install -r requirements.txt
```

Khuyến khích sử dụng môi trường Python riêng nếu máy đã có nhiều thư viện từ các dự án khác. Các lệnh trong hướng dẫn cần được thực hiện bằng cùng một môi trường Python

Nếu gặp lỗi cài đặt PyTorch bản CUDA, máy không có GPU NVIDIA có thể sử dụng bộ PyTorch CPU tương ứng với phiên bản trong `requirements.txt`. Tham khảo [hướng dẫn cài đặt PyTorch](https://pytorch.org/get-started/previous-versions/)

### Bước 4 – Thiết lập file `.env`

File `Server/.env` không được đưa lên GitHub nên người dùng cần tạo file này trước khi chạy Server

Nếu repository đã cung cấp `Server/.env.example`, sao chép file đó bằng lệnh sau khi đang ở thư mục `Server`

```powershell
Copy-Item .env.example .env
```

Nếu chưa có file mẫu, tạo file `.env` trong thư mục `Server` với nội dung

```dotenv
FISHFEED_API_KEY=Group3
```

`Group3` là API Key demo trong cấu hình đã cung cấp của dự án. Giá trị này phải khớp với API Key được biên dịch trong Firmware ESP32 đang sử dụng; nếu tác giả thay đổi Key thì cần sử dụng giá trị mới do tác giả cung cấp

Không cần tạo thủ công `settings.json` và `fishfeed.db` vì Server sẽ khởi tạo chúng khi cần (với phiên bản Server đã bổ sung cơ chế tạo cấu hình mặc định)

## 3. Khởi động hệ thống

Sau khi hoàn thành cài đặt lần đầu, thực hiện lần lượt các bước dưới đây mỗi khi sử dụng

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

Khi ESP32 kết nối với Python Server thành công, Dashboard sẽ hiển thị trạng thái **Đã kết nối ESP32** và cập nhật dữ liệu cảm biến

## 4. Hướng dẫn sử dụng

| Chức năng | Thao tác |
| --- | --- |
| Giám sát hệ thống | Theo dõi mức thức ăn, mực nước, độ đục, độ mở Servo và trạng thái hoạt động trên Dashboard |
| Cho ăn thủ công | Bật hoặc tắt chức năng cho ăn thủ công |
| Cho ăn tự động | Chọn Buổi 1 hoặc Buổi 2, nhấn **Bật video / âm thanh**, sau đó nhấn **Cho ăn tự động** để bắt đầu phiên AI |
| Thay nước | Bật chức năng thay nước trên Dashboard hoặc sử dụng nút nhấn tương ứng trên Wokwi |
| Mô phỏng cảm biến | Điều chỉnh khoảng cách trên cảm biến siêu âm và giá trị độ đục trên Custom Chip để kiểm thử |
| Cài đặt | Thay đổi ngưỡng cảm biến, thời gian dừng AUTO, lượng thức ăn tối đa và độ mở Servo thủ công |
| Lịch sử cho ăn | Theo dõi các bữa ăn tự động đã được ghi nhận trên Dashboard |

## 5. Dừng và cập nhật hệ thống

Để dừng hệ thống, dừng mô phỏng Wokwi, nhấn `Ctrl + C` tại Terminal đang chạy Python Server và đóng Dashboard

Để cập nhật phiên bản mới từ GitHub, dừng hệ thống trước, mở Terminal tại thư mục gốc `AquaFish` và chạy

```powershell
git pull
```

Nếu `requirements.txt` có thay đổi, vào thư mục `Server` và chạy lại `python -m pip install -r requirements.txt`. Các file `.env`, `settings.json` và `fishfeed.db` là dữ liệu cục bộ, không cần tải lại từ GitHub

## 6. Cấu trúc dự án

```text
AquaFish/
├── bin/                        # FFmpeg và FFprobe cho Windows
├── Chips/                      # Custom Chip cảm biến độ đục
├── Firmware/esp32dev/          # Firmware đã biên dịch
│   ├── firmware.bin
│   └── firmware.elf
├── include/                    # Header ESP32
├── src/                        # Source code ESP32
├── Server/
│   ├── dataset/                # Video và âm thanh đầu vào cho demo
│   ├── AI.py
│   ├── HTTP.py
│   ├── model.py
│   ├── database.py
│   ├── dashboard.html
│   ├── best.pt                 # Trọng số mô hình AI
│   ├── requirements.txt
│   └── .env                    # Người dùng tự tạo
├── diagram.json
├── platformio.ini
├── wokwi.toml
└── README.md
```

## 7. Xử lý lỗi thường gặp

| Hiện tượng | Cách xử lý |
| --- | --- |
| `ModuleNotFoundError` | Kiểm tra môi trường Python và cài lại thư viện từ `requirements.txt` |
| `Dat FISHFEED_API_KEY truoc khi chay` hoặc HTTP 401 | Kiểm tra file `Server/.env` và API Key có khớp với Firmware hay không |
| Không tìm thấy FFmpeg | Kiểm tra `bin/ffmpeg.exe`, `bin/ffprobe.exe` và cấu hình PATH trong `AI.py` |
| `firmware not found` | Kiểm tra hai file trong `Firmware/esp32dev/` và đường dẫn trong `wokwi.toml` |
| `chip binary not found` | Kiểm tra `Chips/turbidity.chip.wasm` và cấu hình Custom Chip |
| Dashboard báo mất kết nối ESP32 | Kiểm tra Server đang chạy tại cổng 8000, mô phỏng Wokwi, API Key và kết nối qua `host.wokwi.internal` |
| Không tìm thấy model hoặc dữ liệu demo | Kiểm tra `best.pt`, `dataset/` và tải đầy đủ các file lớn nếu repository sử dụng Git LFS |
| Cổng 8000 đang được sử dụng | Dừng phiên Server cũ hoặc chương trình khác đang sử dụng cổng này |

Chỉ cần cài PlatformIO và Build lại Firmware khi có nhu cầu chỉnh sửa source code ESP32. Không cần huấn luyện lại mô hình AI để chạy bản demo

---

**Tóm tắt:** Clone repository → Cài requirements → Tạo `.env` → Chạy `python HTTP.py` → Chọn `Wokwi: Start Simulator` → Mở Dashboard tại `http://localhost:8000`
