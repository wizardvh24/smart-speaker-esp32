# Điều khiển thiết bị: mock để test và đặc tả cho gateway

```text
VIKA /v1/control  ──command──►  speaker (ESP32-S3)  ──MQTT──►  Mosquitto trên home gateway
                  ◄─ack/result─                      ◄─result/listDevice/event─
```

Speaker là **MQTT client**. Nó kết nối vào broker của gateway (`:1883`, user
`homegateway`), y như cách gateway A nối vào gateway B ở mục 4.3 của tài liệu
gateway. ESP32 không chạy broker.

## 1. Test firmware khi chưa có server VIKA và gateway thật

| Bước | Làm gì |
|---|---|
| 1 | Cài Mosquitto trên PC. Tạo file mật khẩu bằng `mosquitto_passwd -c pw.txt homegateway`. Trong `mosquitto.conf`, đặt `listener 1883 0.0.0.0`, `allow_anonymous false`, `password_file pw.txt`. Mở cổng 1883 trên firewall |
| 2 | `pip install "websockets>=13" "paho-mqtt>=2"` |
| 3 | `python tools/control_mock/mock_gateway.py --password <mật khẩu>`. Nó phát UDP 41234 để speaker tự tìm thấy |
| 4 | `python tools/control_mock/mock_vika_control.py --port 8766` |
| 5 | Sửa `main/network/vika_credentials.h`: đặt `VIKA_CONTROL_URI "ws://<IP PC>:8766/v1/control"` và `GW_MQTT_PASS "<mật khẩu>"`. Build, flash |
| 6 | Trong cửa sổ mock VIKA, gõ `list` rồi `on DC234D010203_0x0002`, `off 0x4A2B_2`, `color DC234D010203_0x0002 255,0,0`... |

Theo dõi toàn bộ bản tin trên broker:

```bash
mosquitto_sub -u homegateway -P <mk> -v -t 'multipleGateway/#' -t 'agentProcess/#' -t 'bridge/#'
```

Các tình huống lỗi nên thử:

| Mock | Kết quả mong đợi ở speaker |
|---|---|
| VIKA: `expired <id>` | `command_result failed expired` |
| VIKA: `dup` | Gửi lại kết quả cũ, **không** publish lần hai |
| VIKA: `dupx` | `failed duplicate_command_id` |
| VIKA: `bad <id>` | `failed device_denied` |
| VIKA: `sync` | `catalogue` có `request_id` |
| Gateway: `--fail` | `failed driver_error` (gateway gửi `DRIVER_ERROR`) |
| VIKA: lệnh tới thiết bị không có trên gateway | `failed device_denied` (gateway gửi `DEVICE_NOT_FOUND`) |
| Gateway: `--no-result` hoặc `--delay 4000` | **Không** gửi `command_result` (log "Không có xác nhận") |
| Gateway: `--compress` | Speaker từ chối, log `encoding=zlib+base64 - firmware chi nhan "raw"` |
| Tắt mock gateway | `failed gateway_unavailable`; sau 75 s mất UDP thì gateway bị xoá khỏi bảng |
| Tắt mock VIKA | Speaker thử lại thưa dần (2 s đến 5 phút); kênh thoại không ảnh hưởng |

## 2. Nhiều gateway trong một LAN

Speaker đối xử mọi `homeGateway` như nhau:

- **Phát hiện:** nghe UDP 41234 và giữ bảng tối đa 8 gateway. Gateway im lặng quá 75 giây
  thì bị xoá khỏi bảng.
- **Danh mục:** hỏi `listDevice` **lần lượt từng gateway** rồi gộp lại. Mỗi thiết bị nhớ
  MAC của gateway đã trả nó. Gateway không trả lời thì giữ nguyên thiết bị cũ của gateway
  đó. Gateway đã mất khỏi bảng thì thiết bị của nó bị xoá.
- **Lệnh:** gửi tới **đúng gateway sở hữu thiết bị**, với `targetGateway` là MAC của
  gateway đó.
- **Kết nối:** SRAM chỉ đủ cho **một** kết nối MQTT, nên speaker luân phiên. Nếu thiết bị
  thuộc gateway khác gateway đang nối, speaker đóng kết nối cũ rồi nối sang, mất thêm
  khoảng 0,3–1 giây cho lệnh đó.
- **Hạn chế:** sự kiện `updateTrait` (G4) chỉ nhận được từ gateway đang nối. Sau mỗi lệnh,
  speaker ở lại gateway vừa điều khiển.

Mỗi gateway phải có **một broker riêng ở IP của nó**, cổng 1883, nên trên một PC chỉ chạy
được **một** `mock_gateway.py`. Muốn thử nhiều gateway thì dùng nhiều máy, hoặc kết hợp
gateway thật với mock.

## 3. Chuẩn giao tiếp với gateway

Chuẩn duy nhất là **[document/speaker_communication.md](../../document/speaker_communication.md)**,
và gateway đã triển khai theo nó. Firmware speaker và `mock_gateway.py` đều làm theo đúng
chuẩn này:

| Việc | Topic | Payload / phản hồi |
|---|---|---|
| Hỏi danh sách (G1) | `multipleGateway/speakerRequest` | `{"command":"listDevice","requestID"}`, trả về `.../speaker/<MAC>/listDevice` dạng `{requestID,status,encoding:"raw",data:[...]}` |
| Điều khiển (G2) | `multipleGateway/speakerRequest` | Nguyên khối `{requestID,typeMessage:"control",dataMessage}` của VIKA |
| Kết quả (G3) | `.../speaker/<MAC>/result` | `{requestID,status:"success",state_source}` hoặc `{…,status:"failed",error}`. Speaker đổi `DEVICE_NOT_FOUND` thành `device_denied` cho VIKA |
| Sự kiện (G4) | `multipleGateway/speaker/event` | Dạng phẳng `{eventType:"updateTrait",deviceEUI,child,trait,value,timeStamp}` |

Mọi bản tin speaker gửi đều bọc envelope liên gateway, với `targetGateway` là MAC của
gateway sở hữu thiết bị.

Ràng buộc từ phía speaker (board không dùng được PSRAM, toàn bộ chạy trong SRAM nội):

- `listDevice` phải là `encoding:"raw"`; bản nén bị từ chối. Cả bản tin tối đa **12 KB**
  (`CONFIG_DEVICE_CONTROL_MAX_LIST_KB`). Nên bỏ `deviceInfo` và `customData`, mỗi thiết bị
  khi đó khoảng 250–350 byte.
- Mỗi nút (`deviceChild`) thành một đích có id `<deviceID>_<child>`. Speaker chỉ giữ 4 trait
  VIKA hỗ trợ và tối đa 32 đích.
- Không có `result` trong khoảng 3 giây (và không quá hạn của lệnh) thì speaker **không**
  báo `succeeded`, nên loa sẽ không nói sai "đã bật".

Gateway chưa cài bản theo chuẩn này: trong menuconfig chọn
`Device control → Đường gửi lệnh → Thẳng driver` và `Xác nhận thực thi → PUBACK` để demo.

Lưu ý phía gateway: phản hồi `listDevice` cho speaker hiện **còn bị đẩy tiếp lên cloud
oneM2M** (log `agent … cloud TX`). Nên chặn để yêu cầu có `origin` là speaker chỉ được trả
về MQTT cho speaker.

## 4. Thử lập lịch (`document/schedule_protocol.md` v0.2)

`mock_vika_control.py` đóng vai phía server của lập lịch:
- gửi `schedule_*` xuống speaker;
- phục vụ file câu nhắc qua HTTP cổng **8767** (`/v1/assets/<id>`, có kiểm Bearer, `Range`
  và mã `416`);
- tự trả `schedule_state_ack`.

Câu nhắc mặc định là WAV PCM tiếng "ting". Muốn thử ADPCM thật thì truyền file vào:

```bash
ffmpeg -i cau_nhac.wav -ar 16000 -ac 1 -c:a adpcm_ima_wav nhac.wav
python tools/control_mock/mock_vika_control.py --port 8766 --reminder-wav nhac.wav
```

Mở cổng 8767 trên firewall của PC để speaker tải được file.

| Lệnh | Việc |
|---|---|
| `sched_once 1` | Nhắc một lần sau 1 phút. Thêm số lần phát lại, ví dụ `sched_once 1 2` |
| `sched_daily 07:30` / `sched_weekly 11:00 1,5` | Lịch lặp |
| `sched_cmd 1 <device_id> On` | Sau 1 phút bật thiết bị, rồi phát tiếng ting |
| `sched_edit 0 12:00` | Sửa giờ lịch #0 (tăng revision) |
| `sched_pause 0` / `sched_resume 0` | Tạm dừng / tiếp tục |
| `sched_dup 0` | Gửi lại đúng revision cũ, mong `status: unchanged` |
| `sched_del 0` / `sched_del all` | Xoá |
| `sched_sync` | Đồng bộ (mock tự hỏi các trang sau, tự xác nhận bia mộ) |
| `sched_list` | Xem các lịch mock đã tạo |

Lát cắt nghiệm thu đầu tiên:
1. `sched_once 2`. Speaker trả `schedule_ack{applied, asset_state:pending}`, tải file, rồi
   gửi `schedule_asset{ready}`.
2. Tắt mock trước giờ chạy. Speaker **vẫn phát nhắc đúng giờ**, vì dùng đồng hồ nội.
3. Bật lại mock. Speaker gửi lại `schedule_fired`, mock trả `schedule_state_ack`.
   Gõ `sched_sync`: lịch hiện là `finished`, và **không chạy lại**.

Log speaker cần xem: `sched_rule: Tu kiem tra luat lich: 17/17 ca DAT`,
`sched: Lap lich san sang`, `sched_audio: Da luu cau nhac`, `sched: Chay lich`.
