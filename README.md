# Điểm danh sinh viên bằng RFID - Wokwi (ESP32 + RC522)

> ## ⚙️ Cấu hình Firebase sau khi clone (bắt buộc)
> Host và secret Firebase **không** được đưa lên git. Mỗi máy tự tạo 2 file từ file mẫu:
>
> | File mẫu (có trên git) | Copy thành (không đưa lên git) | Dùng cho |
> |---|---|---|
> | `sketch/secrets.example.h` | `sketch/secrets.h` | Firmware ESP32 (`FIREBASE_HOST`, `FIREBASE_AUTH`) |
> | `config.example.js` | `config.js` | `dashboard.html`, `kiem_tra_quet_the.html` |
>
> Điền cùng một host (`<project>-default-rtdb.<vùng>.firebasedatabase.app`) và database secret vào cả hai file.
> Firmware đã build (`build/`, `firmware_windows/*.bin`) cũng chứa secret nên không có trên git —
> chạy `build_firmware.ps1` (Windows) hoặc `build_firmware.sh` để build lại.


## 1. Thành phần
- ESP32 DevKit V1
- Module RFID RC522 (SPI) + thẻ RFID ảo (mô phỏng trong Wokwi)
- LCD1602 (chế độ I2C)
- Cảm biến nhiệt độ/độ ẩm DHT22: giám sát môi trường phòng học — cảnh báo vượt ngưỡng (LCD + còi + LED đỏ), lưu lịch sử vẽ biểu đồ, báo lỗi cảm biến (xem mục "Giám sát môi trường")
- Buzzer
- LED xanh (báo điểm danh thành công) + LED đỏ (báo thẻ không hợp lệ)
- WiFi ảo "Wokwi-GUEST" của Wokwi có internet thật -> cho phép gửi dữ liệu lên Firebase Realtime Database

## 2. Sơ đồ chân (đã khai báo sẵn trong diagram.json)
| Thiết bị       | Chân ESP32 |
|----------------|-----------|
| RC522 SDA(SS)  | GPIO 5    |
| RC522 SCK      | GPIO 18   |
| RC522 MOSI     | GPIO 23   |
| RC522 MISO     | GPIO 19   |
| RC522 RST      | GPIO 4    |
| LCD1602 SDA    | GPIO 21   |
| LCD1602 SCL    | GPIO 22   |
| Buzzer         | GPIO 15   |
| LED xanh       | GPIO 2    |
| LED đỏ         | GPIO 14   |
| DHT22 SDA      | GPIO 13   |

> Ngoài ra code dùng **nút BOOT có sẵn trên board** (GPIO 0) để cấu hình WiFi và đăng ký thẻ — không phải đấu thêm nút nào.

## 3. Cách tạo project trên wokwi.com
1. Vào https://wokwi.com/projects/new/esp32 để tạo project ESP32 mới.
2. Mở tab **sketch.ino** của project mới tạo, xóa hết, dán nội dung từ file `sketch/sketch.ino` trong thư mục này.
3. Mở tab **diagram.json**, xóa hết, dán nội dung từ file `diagram.json` trong thư mục này.
4. Vào tab thư viện (icon hình quyển sách bên trái) hoặc bấm "Library Manager", thêm 4 thư viện:
   - `MFRC522` (tác giả GithubCommunity / miguelbalboa)
   - `LiquidCrystal I2C` (tác giả Frank de Brabander)
   - `DHT sensor library` (tác giả Adafruit)
   - `Adafruit Unified Sensor` (dependency bắt buộc của thư viện DHT)
   - `ArduinoJson` (đọc danh sách sinh viên tải về từ Firebase)
5. Bấm nút Play (▶) để chạy mô phỏng.

## 4. Chạy trên VS Code bằng Wokwi extension (wokwi.toml)

Khác với wokwi.com (biên dịch trên cloud), **Wokwi for VS Code không tự compile code** — bạn phải build firmware (.bin/.elf) trước bằng Arduino CLI, Wokwi chỉ nạp file đã build sẵn để mô phỏng.

### 4.1. Cài công cụ
1. Cài extension **Wokwi for VS Code** từ VS Code Marketplace, và kích hoạt license (License Manager trong extension, dùng tài khoản Wokwi, bản miễn phí dùng được).
2. Cài **Arduino CLI**: `brew install arduino-cli` (macOS).
3. Cài core ESP32 và các thư viện cần dùng:
   ```bash
   arduino-cli core update-index --additional-urls https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
   arduino-cli core install esp32:esp32 --additional-urls https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
   arduino-cli lib install "MFRC522" "LiquidCrystal I2C" "DHT sensor library" "Adafruit Unified Sensor" "ArduinoJson"
   ```

### 4.2. Build firmware
Trong thư mục project này (`iot_rfid_attendance_wokwi/`), chạy:
```bash
arduino-cli compile --fqbn esp32:esp32:esp32 --output-dir build ./sketch
```
> Lưu ý: file sketch nằm trong thư mục con `sketch/` (tên thư mục con phải trùng tên file `.ino` theo quy ước của Arduino CLI — đây là lý do dùng `./sketch` thay vì `.`).

Lệnh này tạo ra `build/sketch.ino.bin` và `build/sketch.ino.elf`, đúng với đường dẫn đã khai báo trong `wokwi.toml`:
```toml
[wokwi]
version = 1
firmware = 'build/sketch.ino.bin'
elf = 'build/sketch.ino.elf'
```
(File `wokwi.toml` đã có sẵn trong thư mục này, không cần tạo lại.)

### 4.3. Chạy mô phỏng
1. Mở thư mục `iot_rfid_attendance_wokwi/` trong VS Code (phải mở đúng thư mục chứa `wokwi.toml` và `diagram.json` làm workspace root).
2. Bấm **F1**, chọn **"Wokwi: Start Simulator"**.
3. Nếu báo lỗi `wokwi.toml configuration file not found in workspace` → kiểm tra lại đã mở đúng thư mục gốc chứa file này chưa.
4. Nếu báo lỗi `firmware binary ... not found` → chạy lại bước build 4.2, kiểm tra đường dẫn `build/sketch.ino.bin` có tồn tại không.
5. Mỗi khi sửa code trong `sketch/sketch.ino`, phải build lại (bước 4.2) rồi mới "Wokwi: Start Simulator" lại để thấy thay đổi — VS Code không tự build lại như wokwi.com.

### 4.4. Nạp vào board ESP32 thật
Chạy `./build_firmware.sh` — script build rồi đóng gói sẵn các file `.bin` vào thư mục `firmware_windows/`, kèm hướng dẫn chi tiết trong `firmware_windows/HUONG_DAN_NAP_WINDOWS.txt`.

Có 3 cách nạp, **không cần cài Arduino IDE**:

| Cách | Cần cài gì | Ghi chú |
|---|---|---|
| **Trình duyệt** — [esptool-js](https://espressif.github.io/esptool-js/) | Không cài gì | Khuyên dùng. Chrome hoặc Edge (bản 89+). Chọn file `esp32_full_0x0.bin`, sửa ô Offset thành `0x0`, bấm Program. Mục **Console** của trang dùng luôn làm Serial Monitor (115200) |
| **Flash Download Tool** | Tải .exe của Espressif | Phần mềm GUI chính chủ, chạy offline |
| **esptool** | Python + `pip install esptool` | Dòng lệnh, tiện khi muốn viết script |

> Firefox và Safari **không** nạp được bằng cách 1 vì thiếu Web Serial API.
> Nhớ cài driver USB (CH340 hoặc CP2102) trước, nếu không Windows sẽ không hiện cổng COM.

## Giám sát môi trường phòng học (DHT22)
- **Ngưỡng cảnh báo** mặc định theo QCVN 26:2016/BYT: nhiệt độ 18–32 °C, độ ẩm 40–80 %. Sửa ở mục *Môi trường phòng học* trên `dashboard.html` (node `envConfig`); ESP32 tự tải trong ≤ 10 giây và lưu vào NVS.
- **Vượt ngưỡng** → LCD chuyển ngay sang màn hình cảnh báo (`!! QUA NONG !!`, `!! DO AM CAO !!`…), còi kêu 3 tiếng ngắn, LED đỏ chớp mỗi 2 giây cho tới khi về lại ngưỡng (có độ trễ 0,5 °C / 2 % để không bật tắt liên tục). Tắt còi/LED bằng ô *Bật còi + LED* trên dashboard.
- **Nhiệt độ cảm nhận** (heat index) tính từ nhiệt độ + độ ẩm, hiện trên LCD và dashboard kèm mức độ (theo NOAA) và gợi ý xử lý.
- **Lỗi cảm biến**: đọc hỏng 3 lần liên tiếp (~7,5 s) → LCD báo `LOI-kiem tra day`, không ghi số cũ vào bản điểm danh nữa, dashboard hiện "Lỗi cảm biến".
- **Lịch sử**: 5 phút lưu 1 điểm vào `envLog/<epoch giây>` (cần WiFi + giờ NTP), giữ 7 ngày, ESP32 tự xoá điểm cũ. Dashboard vẽ biểu đồ 24 giờ / 7 ngày, có min/max/trung bình và % thời gian trong ngưỡng.
- **Nhật ký cảnh báo**: mỗi lần bắt đầu/kết thúc cảnh báo ghi vào `envAlerts`, xem ở bảng *Cảnh báo gần đây*.
- Thử trên Wokwi: click vào DHT22 trong lúc mô phỏng, kéo thanh nhiệt độ lên > 32 °C.

## Thông báo Telegram
ESP32 gửi tin nhắn về Telegram khi có sự kiện, và trả lời lệnh gửi tới bot. Board gọi thẳng Bot API bằng HTTPS, **không cần thêm thư viện**.

| Sự kiện | Tin nhắn |
|---|---|
| Điểm danh thành công | ✅ Tên SV, lớp đang điểm danh, UID, giờ quẹt, nhiệt độ/độ ẩm — gửi **sau khi bản ghi đã lên Firebase**, bản gửi bù sau khi mất mạng có ghi chú |
| Đã điểm danh rồi | ℹ️ SV quẹt lại khi đã điểm danh hôm nay: tên, lớp, UID, giờ quẹt (cùng 1 thẻ chỉ báo 1 lần/phút) |
| Quét sai lớp | ⚠️ Tên SV, lớp đang điểm danh |
| Thẻ lạ | ❌ UID thẻ (cùng 1 thẻ chỉ báo 1 lần/phút) |
| Môi trường | 🔥/❄️/💦/🏜 Bắt đầu và kết thúc vượt ngưỡng, lỗi cảm biến DHT22 |
| Thiết bị | 🟢 Board khởi động, 🔄 có mạng trở lại (kèm thời gian mất mạng) |

**Lệnh của bot** (gõ `/` trong Telegram để thấy menu): `/status` trạng thái máy · `/homnay` SV đã điểm danh · `/vang` SV chưa điểm danh (theo lớp đang chọn) · `/moitruong` nhiệt độ, độ ẩm · `/id` xem chat ID. Bot chỉ trả lời đúng chat ID đã cấu hình; người khác nhắn sẽ nhận lại chat ID của họ.

### Cài đặt
1. Trên Telegram nhắn `/newbot` cho **@BotFather**, đặt tên → nhận **bot token**.
2. Nhắn `/start` cho bot vừa tạo (hoặc thêm bot vào nhóm lớp).
3. Mở `dashboard.html` → tab **Cài đặt** → **Thông báo Telegram**: dán token, bấm **Lấy chat ID** → **Lưu** → **Gửi thử từ ESP32**. Góc phải thẻ hiện kết quả lần gửi gần nhất (`✓ Gửi được` hoặc mã lỗi).
   - Hoặc ghi sẵn vào `sketch/secrets.h` (`TELEGRAM_BOT_TOKEN`, `TELEGRAM_CHAT_ID`) rồi build lại. Ô trên dashboard để trống = dùng giá trị trong firmware.
   - Board đang chạy với token đó sẽ "đọc mất" tin nhắn nên nút **Lấy chat ID** có thể không thấy gì → nhắn `/id` cho bot.
4. Chọn loại thông báo muốn nhận bằng các ô tick. Cấu hình lưu ở node `telegram` trên Firebase và trong NVS của board (mất mạng/khởi động lại vẫn giữ).

Gửi thử qua Serial Monitor: gõ `TGTEST`.

> **Mạng chặn Telegram:** nếu thẻ cấu hình báo `Lỗi 0: Không kết nối được api.telegram.org`, mạng đang chặn Telegram. Dùng hotspot 4G khác nhà mạng, hoặc dựng một proxy chuyển tiếp Bot API (vd Cloudflare Worker) rồi khai báo `#define TELEGRAM_API_HOST "ten-proxy.workers.dev"` trong `secrets.h`. Khi không tới được Telegram, board tạm nghỉ 30 giây giữa các lần thử để không làm chậm việc gửi điểm danh lên Firebase.
>
> Bot token lưu trong Firebase (node `telegram`) và đọc được bằng database secret — cùng mức bảo mật với phần còn lại của đồ án. Lộ token thì nhắn `/revoke` cho @BotFather để đổi.

## 5. Giả lập quẹt thẻ RFID trong Wokwi
Wokwi không có một "thẻ vật lý" riêng trên canvas. Để giả lập quẹt thẻ:
1. Trong lúc mô phỏng đang chạy, click vào module RC522 trên sơ đồ.
2. Một bảng điều khiển nhỏ hiện ra cho phép bạn nhập/chọn UID giả lập rồi bấm nút để "trình thẻ" (simulate card present).
3. Mở Serial Monitor (icon màn hình bên dưới) để xem UID vừa đọc được, dạng `A3 2B 1C 4D`.
4. Copy UID đó rồi thêm vào danh sách sinh viên — **không cần sửa code**. Hai cách:
   - Mở `dashboard.html`, bấm **+ Thêm sinh viên**, dán UID và gõ tên; hoặc
   - Click nút **BOOT** trên board ESP32 trong Wokwi để vào chế độ đăng ký, rồi quẹt thẻ (xem mục 8.3).

> Mẹo: chạy thử 1 lần trước chỉ để lấy UID ngẫu nhiên Wokwi gán cho mỗi lần "quẹt", sau đó mới cập nhật danh sách sinh viên cho khớp.

> Lần đầu chạy, board tự nạp sẵn 3 sinh viên mẫu (`Nguyen Van A`, `Tran Thi B`, `Le Van C`) và đẩy lên Firebase. Dùng board thật thì cứ xoá 3 dòng đó trên dashboard rồi đăng ký thẻ thật.

## 6. Luồng hoạt động
**Chế độ thường**
- Màn hình chờ: LCD tự đổi qua lại mỗi 3 giây giữa màn hình "Quet the RFID" (kèm trạng thái WiFi) và nhiệt độ/độ ẩm đọc từ DHT22.
- Quẹt thẻ hợp lệ lần đầu -> LCD hiện tên sinh viên + "Diem danh OK", LED xanh sáng, buzzer bíp 1 lần, gửi dữ liệu (UID, tên, nhiệt độ, độ ẩm, thời gian) lên Firebase Realtime Database.
- Quẹt lại thẻ đã điểm danh -> LCD báo "Da diem danh roi", không gửi lại.
- Quẹt thẻ lạ (chưa đăng ký) -> LCD báo "The khong hop le / Bam BOOT de them", LED đỏ sáng, buzzer bíp 2 lần.
- Mất WiFi -> vẫn điểm danh bình thường, bản ghi vào hàng đợi và tự gửi bù khi có mạng lại.

**Chế độ đăng ký thẻ** (bấm nút BOOT lúc đang chạy — xem mục 8.3)
- LCD hiện "CHE DO DANG KY", quẹt thẻ nào là thẻ đó được lưu vào board + đẩy lên Firebase với tên tạm `SV n`.
- Bấm BOOT lần nữa, hoặc để yên 60 giây, thì quay về chế độ thường.

**Chế độ cấu hình WiFi** (giữ nút BOOT 3 giây — xem mục 8.2)
- Board phát WiFi riêng `DiemDanh-Setup`, vào bằng điện thoại để chọn mạng và nhập mật khẩu.

## 7. Cấu hình Firebase Realtime Database để nhận log điểm danh
1. Vào [Firebase Console](https://console.firebase.google.com/) -> **Add project** -> tạo project mới (không cần Google Analytics).
2. Trong project, vào menu **Build > Realtime Database** -> **Create Database** -> chọn vị trí server -> chọn **Start in test mode** (cho demo đồ án; mục đích học tập thì không cần rule phức tạp).
3. Sau khi tạo xong, copy **host** hiển thị trên URL, ví dụ:
   `https://iot-attendance-abc12-default-rtdb.asia-southeast1.firebasedatabase.app/`
   -> chỉ lấy phần `iot-attendance-abc12-default-rtdb.asia-southeast1.firebasedatabase.app` (bỏ `https://` và dấu `/` cuối).
4. Lấy **Database secret** (legacy): vào biểu tượng bánh răng (⚙) cạnh "Project Overview" -> **Project settings** -> tab **Service accounts** -> **Database secrets** -> copy secret hiển thị.
   > Đây là cách đơn giản nhất để ESP32 gọi REST API mà không cần SDK Firebase phức tạp. Chỉ dùng cho demo/đồ án — môi trường thật nên dùng Firebase Auth + rule chi tiết hơn.
5. Dán 2 giá trị vào `sketch/sketch.ino`:
   ```cpp
   const char* firebaseHost = "iot-attendance-abc12-default-rtdb.asia-southeast1.firebasedatabase.app";
   const char* firebaseAuth = "DATABASE_SECRET_BAN_COPY_O_TREN";
   ```
6. Nạp lại code, quẹt thẻ hợp lệ -> vào tab **Realtime Database** trên Firebase Console, node `attendance` sẽ tự xuất hiện các bản ghi mới (mỗi bản ghi có key tự sinh, gồm `uid`, `name`, `temperature`, `humidity`, `timestamp`).

Nếu không cần gửi lên Firebase (giáo viên chỉ yêu cầu demo local), bạn có thể bỏ qua bước này — không cần sửa code. Không có WiFi thì ESP32 tự chạy ở chế độ offline, phần đọc thẻ + cảm biến + hiển thị + buzzer/LED vẫn hoạt động đầy đủ.

> File `google_apps_script.gs` vẫn còn giữ trong thư mục này nếu bạn muốn quay lại dùng Google Sheet thay cho/song song với Firebase — chỉ cần viết lại hàm gửi dữ liệu trong `sketch.ino` để POST sang URL Apps Script như phiên bản cũ.

## 8. Kết nối WiFi để ESP32 đồng bộ với giao diện

### 8.1. Dữ liệu đi đường nào
ESP32 **không** nói chuyện trực tiếp với `dashboard.html`. Cả hai cùng nối vào Firebase:

```
ESP32  --(WiFi, HTTPS)-->  Firebase Realtime Database  <--(HTTPS)--  dashboard.html
         ghi lên khi quét thẻ            nơi lưu dữ liệu           đọc về mỗi 5 giây
```

Nghĩa là **không cần ESP32 và máy tính ở cùng một mạng WiFi**. ESP32 dùng hotspot điện thoại, máy tính dùng WiFi nhà, vẫn đồng bộ bình thường — miễn là cả hai đều ra được Internet và **dùng chung một `firebaseHost`**.

### 8.2. Nối WiFi cho board thật — cấu hình bằng điện thoại
**Không cần sửa code, không cần nạp lại.** Board tự phát ra một mạng WiFi riêng để bạn vào khai báo:

1. Cắm điện, để board chạy bình thường.
2. **Giữ nút BOOT khoảng 3 giây** rồi thả.
3. LCD hiện `Cau hinh WiFi` / `DiemDanh-Setup`. Lúc này board đang phát WiFi:
   - Tên: **`DiemDanh-Setup`**
   - Mật khẩu: **`12345678`**
4. Lấy **điện thoại** nối vào mạng đó. Trang cấu hình thường tự hiện ra; nếu không, mở trình duyệt gõ **`192.168.4.1`**.
5. Chọn tên WiFi thật trong danh sách (board đã quét sẵn), nhập mật khẩu, bấm **Lưu và khởi động lại**.
6. Board tự khởi động lại và nối vào WiFi đó.

Cấu hình lưu trong bộ nhớ trong của ESP32 (NVS) — **mất điện không mất**. Mang lên trường demo cần đổi sang WiFi khác thì làm lại 6 bước trên, không cần đụng tới máy tính.

> Nút BOOT làm 2 việc, phân biệt bằng thời gian giữ: **bấm nhanh** = đăng ký thẻ, **giữ 3 giây** = cấu hình WiFi.
> Đừng giữ BOOT lúc cắm điện — làm vậy ESP32 vào chế độ nạp firmware chứ không chạy chương trình.

> **Trên Wokwi** thì bỏ qua mục này: board tự nối `Wokwi-GUEST` sẵn.
> Muốn đổi WiFi mặc định cho bản mô phỏng thì sửa `DEFAULT_SSID` / `DEFAULT_PASSWORD` trong `sketch.ino`.

Kiểm tra `firebaseHost` trong `sketch.ino` và trong `dashboard.html` (mục **Cấu hình kết nối Firebase**) phải **giống hệt nhau**. Khác host là mỗi bên một database, quét thẻ mãi giao diện cũng không thấy gì.

### 8.3. Đăng ký thẻ sinh viên — bằng nút BOOT
Thẻ RFID thật có UID khác thẻ mô phỏng, nên phải đăng ký trước. Cũng **không cần nạp lại code**:

1. Để board chạy bình thường (LCD hiện `Quet the RFID`).
2. **Bấm nút BOOT** một cái → LCD đổi sang `CHE DO DANG KY`.
3. Quẹt lần lượt từng thẻ. Mỗi thẻ kêu 1 tiếng, LCD hiện `Da dang ky!` kèm tên tạm `SV 1`, `SV 2`…
4. Bấm BOOT lần nữa để thoát (hoặc để yên 60 giây, board tự thoát).
5. Mở `dashboard.html` — các thẻ vừa đăng ký hiện ở bảng **Danh sách sinh viên** với nhãn *chưa đặt tên*. **Bấm vào tên** để gõ tên thật.

Tên sửa trên dashboard sẽ tự về lại board sau khoảng 1 phút (board tải lại danh sách từ Firebase mỗi 60 giây), nên LCD sẽ hiện đúng tên sinh viên khi quẹt thẻ.

Danh sách thẻ lưu cả trong board (NVS) lẫn trên Firebase, nên **mất điện hay mất mạng đều không mất**.

### 8.4. Những mạng ESP32 KHÔNG vào được
Đây là nguyên nhân thường gặp nhất khi "nạp code xong mà không lên dữ liệu":

| Loại mạng | Vào được? | Ghi chú |
|---|---|---|
| WiFi 2.4GHz thường (WPA2) | Có | Trường hợp bình thường |
| WiFi 5GHz | **Không** | ESP32 không có phần cứng 5GHz. Router 2 băng tần thường đặt trùng tên → vào Cài đặt router tách tên băng tần 2.4GHz ra |
| WiFi có trang đăng nhập (captive portal) | **Không** | WiFi trường, quán cà phê, khách sạn — ESP32 không bấm được nút "Đồng ý" |
| WiFi trường cần tài khoản (WPA2-Enterprise) | **Không** | Cần user/password riêng, code này không hỗ trợ |
| Hotspot điện thoại | Có | **Cách chắc ăn nhất khi demo trước lớp** |

> Phát hotspot iPhone: Settings → Personal Hotspot → bật **Maximize Compatibility** (ép về 2.4GHz).
> Android: Hotspot settings → AP Band → chọn **2.4 GHz**.

Tên WiFi và mật khẩu **phân biệt chữ hoa/chữ thường**, và không nên có dấu tiếng Việt hay emoji.

### 8.5. Xem ESP32 đã kết nối chưa
**Trên LCD** (màn hình chờ):
- Góc phải hàng trên: `*` = đã có WiFi, `!` = mất WiFi
- Hàng dưới: `WiFi da ket noi` / `WiFi mat ket noi` / `Cho gui: N` (còn N bản ghi chưa gửi được)

**Trên Serial Monitor** (115200 baud): in ra IP và cường độ sóng khi kết nối xong:
```
WiFi da ket noi: 192.168.1.42
Cuong do song (RSSI): -57 dBm
Da dong bo gio: 07/12/2026 19:48:10
```

**Trên dashboard**: thanh trạng thái đầu trang hiện `ESP32: Online · WiFi <tên> · <IP> · <RSSI> dBm`. ESP32 gửi "heartbeat" mỗi 20 giây; quá 60 giây không thấy thì chuyển sang `ESP32: Offline`. Nhờ vậy bạn phân biệt được "chưa ai quẹt thẻ" với "ESP32 chết mạng".

### 8.6. Mất mạng giữa chừng thì sao
Code đã xử lý sẵn 3 tình huống hay gặp khi demo:
1. **Tự kết nối lại:** mất WiFi thì cứ 10 giây ESP32 tự thử lại, không cần reset board.
2. **Không mất dữ liệu:** quẹt thẻ lúc không có mạng → bản ghi được cất vào hàng đợi trong RAM (tối đa 10 bản ghi), có mạng trở lại là **tự gửi bù** lên Firebase. LCD hiện `Cho gui: N` để bạn biết còn bao nhiêu bản ghi đang chờ.
3. **Đúng giờ quẹt thẻ:** ESP32 lấy giờ chuẩn từ Internet (NTP, GMT+7) ngay khi kết nối, nên bản ghi gửi bù vẫn lưu **đúng thời điểm quẹt thẻ** chứ không phải lúc gửi lên. Nếu chưa lấy được giờ NTP thì dùng giờ server của Firebase như trước.

> Hàng đợi nằm trong RAM nên **mất điện / reset board là mất**. Với demo đồ án thì đủ dùng; muốn chắc hơn thì lưu vào Preferences (NVS) — xem mục mở rộng cuối file.

### 8.7. Nạp code xong mà dashboard vẫn trống — kiểm tra theo thứ tự
1. Mở **Serial Monitor** (115200). Thấy một dãy dấu `.` rồi `Khong ket noi duoc WiFi` → sai tên/mật khẩu WiFi, hoặc mạng 5GHz. Xem lại mục 8.3.
2. Thấy `WiFi da ket noi: <IP>` nhưng quẹt thẻ không lên → xem dòng `Firebase response code`:
   - `200` → gửi thành công, lỗi nằm ở phía dashboard (sai host, xem bước 4)
   - `401` → sai `firebaseAuth` (database secret)
   - `404` → sai `firebaseHost`
   - `-1` → mạng chập chờn, ESP32 sẽ tự thử lại
3. Quẹt thẻ mà LCD báo `The khong hop le` → thẻ chưa đăng ký. Bấm nút BOOT rồi quẹt lại (mục 8.3).
4. Vào Firebase Console → **Realtime Database**, xem node `attendance` có bản ghi mới không. Có mà dashboard không hiện → `firebaseHost`/secret trong `dashboard.html` khác trong `sketch.ino`.
5. Dashboard báo `Không tải được dữ liệu` → host còn thừa `https://` hoặc dấu `/` ở cuối, hoặc máy tính mất mạng.

## 9. Giao diện quản lý điểm danh (`dashboard.html`)

Firebase chỉ là nơi *chứa* dữ liệu, nhìn trên Firebase Console rất khó dùng để demo. File `dashboard.html` là giao diện web xem/quản lý điểm danh, viết trong 1 file duy nhất, **không cần cài gì, không cần web server** — chỉ double-click để mở bằng trình duyệt.

### 9.1. Cách dùng
1. Double-click `dashboard.html` (hoặc kéo thả vào Chrome/Edge/Safari).
2. Trang tự kết nối Firebase bằng host/secret đã khai báo sẵn, tự tải lại dữ liệu **mỗi 5 giây** — quẹt thẻ trên ESP32 là vài giây sau thấy xuất hiện trên màn hình.
3. Muốn đổi sang Firebase khác: mở mục **Cấu hình kết nối Firebase** ở đầu trang, nhập host + database secret, bấm **Lưu & kết nối**. Cấu hình lưu trong trình duyệt (localStorage).

### 9.2. Các chức năng
| Khu vực | Chức năng |
|---|---|
| Thẻ thống kê | Tổng lượt điểm danh, số sinh viên có mặt / tổng số + tỉ lệ %, số sinh viên vắng, nhiệt độ & độ ẩm của lần quẹt gần nhất |
| Trạng thái ESP32 | Thanh đầu trang hiện `ESP32: Online · WiFi <tên> · <IP> · <RSSI> dBm`, hoặc `Offline` kèm giờ thấy lần cuối |
| Danh sách sinh viên | Hiện trạng thái **Có mặt / Vắng** và giờ điểm danh. Thêm / sửa tên / xoá sinh viên — lưu thẳng lên Firebase, ESP32 tự tải về |
| Lịch sử điểm danh | Bảng đầy đủ: thời gian, họ tên, UID, nhiệt độ, độ ẩm. Lọc theo ngày, tìm theo tên/UID, xoá từng bản ghi |
| Xuất CSV | Tải file CSV (có BOM UTF-8 nên Excel mở đúng tiếng Việt) theo đúng bộ lọc đang chọn — tiện đính kèm báo cáo |
| Biểu đồ theo giờ | Cột số lượt điểm danh theo từng giờ trong ngày |
| Xoá toàn bộ dữ liệu | Xoá sạch node `attendance` trên Firebase (có hỏi xác nhận) — dùng để reset trước khi demo |

### 9.3. Lưu ý
- Database secret nằm ngay trong file HTML phía client nên ai mở file cũng đọc được. Chấp nhận được với đồ án/demo, **không dùng cho hệ thống thật** (hệ thống thật cần Firebase Auth + rule phân quyền).
- Danh sách sinh viên nằm ở node `students` trên Firebase, **dùng chung giữa dashboard và ESP32**. Sửa tên trên dashboard thì board tự cập nhật sau ~60 giây; đăng ký thẻ trên board thì dashboard thấy ngay ở lần tải kế tiếp.
- Xoá một sinh viên trên dashboard nghĩa là **ESP32 sẽ không nhận thẻ đó nữa**.
- Tên dạng `SV 1`, `SV 2`… là tên tạm do board tự đặt lúc đăng ký thẻ, hiện kèm nhãn *chưa đặt tên*. Bấm vào tên để sửa lại.
- Nếu trang báo "Không tải được dữ liệu": kiểm tra lại host (không có `https://`, không có `/` ở cuối), secret, và máy có mạng không.

## 10. Mở rộng gợi ý cho báo cáo đồ án
- Hiển thị đồng hồ thời gian thực lên LCD ở màn hình chờ (code đã đồng bộ NTP sẵn, chỉ cần `getLocalTime()` rồi `strftime()` ra chuỗi `HH:MM:SS`).
- Lưu hàng đợi chờ gửi và danh sách "đã điểm danh" vào Preferences (NVS) — hiện hai thứ này còn nằm trong RAM nên reset board là mất (danh sách sinh viên và cấu hình WiFi thì đã lưu NVS rồi).
- Reset danh sách "đã điểm danh" mỗi ngày theo giờ NTP, để hôm sau quẹt lại không báo "Da diem danh roi".
- Thêm chế độ "mở cửa điểm danh" theo khung giờ (so sánh với giờ NTP) để báo "điểm danh muộn".
- Thêm servo mô phỏng cửa/barrier, tự mở khi điểm danh hợp lệ rồi tự đóng lại sau vài giây.
