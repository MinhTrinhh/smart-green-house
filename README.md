# Greenhouse IoT Controller

Prototype using an ESP32 DevKit, ESP32-S3, DHT11, fan, servo-operated vent,
and optional laptop gateway. The S3 hosts local controls; the gateway adds
history and optional Core IoT connectivity.

## Quick start

1. **Get the source.** Clone the project and open its folder:

   ```sh
   git clone https://github.com/MinhTrinhh/smart-green-house.git
   cd smart-green-house
   ```

2. **Prepare hardware.** Connect DHT11 data to GPIO 4, the fan relay/driver
   input to GPIO 26, and the vent servo signal to GPIO 18. Use suitable
   external supplies for the fan and servo; never power them from ESP32 GPIOs.
3. **Configure the boards.** Create private `config.h` files in
   `esp-devkit/include/` and `esp-s3/include/`. Set the actual pins, Wi-Fi
   details, shared 2.4 GHz channel, and peer MAC addresses. Keep passwords and
   tokens out of Git.
4. **Pair the boards.** Initially use zero peer MAC addresses and flash both
   boards. Open serial monitors at 115200 baud to read the DevKit STA MAC and
   S3 SoftAP MAC. Put each address in the other board's configuration, then
   flash both again. Use the same ESP-NOW channel on both boards.
5. **Build and flash** from the project root (replace `PORT` with each board's
   serial port):

   ```sh
   pio run -d esp-devkit
   pio run -d esp-s3
   pio run -d esp-devkit -t upload -p PORT
   pio run -d esp-s3 -t upload -p PORT
   ```

6. **Open local control.** Connect to the same router as the S3 and open its
   printed IP address, or join the S3 SoftAP and open `http://192.168.4.1/`.
   Confirm readings, then try the fan and vent controls separately.
7. **Optional laptop gateway.** Install dependencies and run the gateway:

   ```sh
   cd local-gateway
   python3 -m venv .venv
   .venv/bin/python -m pip install -r requirements.txt
   # Create .env with S3_BASE_URL and POLL_INTERVAL_SECONDS=5
   .venv/bin/python gateway.py
   ```

   Set `S3_BASE_URL` to the S3 router address or `http://192.168.4.1` when
   connected to its SoftAP. Open `http://127.0.0.1:8000/` on the laptop.
8. **Optional Core IoT.** Add the gateway host, port, TLS setting, gateway
   token, and device name to `.env`. Configure the matching virtual device in
   Core IoT. Without a token, local gateway operation remains available.

For simulated gateway readings, set `S3_BASE_URL=mock`. See Chapter 6 of the
report for environment requirements and setup details.
