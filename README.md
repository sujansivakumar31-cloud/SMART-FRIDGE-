# Smart Fridge Expiry Tracker

An ESP32 device that tracks the expiry dates of food and warns you before it spoils. Items are added from a phone: scan the barcode, add the expiry date, and send it to the fridge over Wi-Fi.

**Live scanner page:** https://gregarious-maamoul-7f30a7.netlify.app/

## The problem
Food is thrown away because nobody remembers the expiry date. Items hide at the back of the fridge, printed dates are small, and nothing reminds you at the right time.

## How it works
1. **Scan:** the phone camera reads the product barcode and looks up the product name (Open Food Facts).
2. **Add the date:** a barcode holds only a product number, **not the expiry date**. So the date is read from a photo of the pack (OCR), picked on a calendar, or entered as shelf-life days. The user always checks it before sending.
3. **Send:** the phone page publishes the item over MQTT; the ESP32 receives it over Wi-Fi and saves it in flash memory.
4. **Alert:** a DS3231 real-time clock gives the true date. The ESP32 works out days left for every item and shows the status on an OLED.

| Days left | Status | LED | Buzzer |
|---|---|---|---|
| Less than 0 | EXPIRED! | Red | Beeping |
| 0 to 2 | USE SOON! | Red | Beeping |
| 3 or more | FRESH | Green | Silent |

If **any** item is at 2 days or fewer, the red LED and buzzer turn on for the whole fridge. The UP and DOWN buttons browse items; SELECT mutes the buzzer. Alerts keep working when Wi-Fi is down.

## Hardware
ESP32 dev board, SSD1306 OLED (128x64, I2C), DS3231 RTC, active buzzer, red and green LEDs with resistors, 3 push buttons, breadboard, jumper wires, USB power.

| Part | ESP32 pin |
|---|---|
| OLED + RTC SDA / SCL | GPIO 21 / 22 |
| Green LED | GPIO 26 |
| Red LED | GPIO 27 |
| Buzzer | GPIO 25 |
| UP / DOWN / SELECT buttons | GPIO 18 / 19 / 23 (to GND, internal pull-ups) |

## Setup
1. **Arduino IDE:** install the *esp32 by Espressif Systems* board package and these libraries: Adafruit SSD1306, RTClib, PubSubClient, ArduinoJson (**version 7.x**).
2. **Edit `firmware/smart_fridge.ino`:** set `WIFI_SSID`, `WIFI_PASS` (a **2.4 GHz** network; the ESP32 cannot use 5 GHz) and a long random `FRIDGE_ID`.
3. **Upload** with board *ESP32 Dev Module*. The OLED should show **ONLINE** after a few seconds.
4. **Host the phone page:** put `web/index.html` online over **HTTPS** (GitHub Pages or Netlify), because phone cameras need HTTPS.
5. **Use it:** open the page, enter the same `FRIDGE_ID`, tap **Connect**, then scan, set the date and tap **Send to fridge**.

## Notes
- The default broker is the free public `broker.hivemq.com`. Anyone who knows your Fridge ID can send items, so keep the ID private and random.
- OCR can misread printed dates; always check the date against the pack.
- Never commit your real Wi-Fi name, password or Fridge ID.

## Repository layout
- `firmware/` ESP32 program
- `web/` phone scanner page
- `docs/` presentation
- `images/` photos of the prototype

## Future scope
Phone notifications, better automatic date reading, editing items on the device, remembering scanned products, and sensors to detect spoilage.

## Team
Zero Short: Sujan S

## License
MIT, see `LICENSE`.
