# Windows first flash

Target is a provisional 4 MiB ESP32-S3 configuration, not verified on the actual board. Disconnect the CAN transceiver and vehicle for the first flash. Use a data-capable USB cable. Check device manager for COM port. Install Python and run:

    py -m pip install esptool==4.8.1
    py -m esptool --chip esp32s3 --port COM5 flash_id

Replace COM5 with the actual port. Confirm that the detected chip is ESP32-S3 and the detected flash size is at least 4 MB. If not, stop. If needed, hold BOOT and tap RESET per the specific board, then check the COM port again. Back up any existing firmware before overwriting.

After successful CI, extract the artifact and, from that folder, on an ESP32-S3 confirmed compatible with the generic DIO 4 MB profile:

    py -m esptool --chip esp32s3 --port COM5 --baud 460800 write_flash --flash_mode dio --flash_size 4MB 0x0 bootloader.bin 0x8000 partitions.bin 0xe000 boot_app0.bin 0x10000 firmware.bin

If the board does not boot, disconnect vehicle wiring and diagnose the USB boot log; do not connect to the vehicle. No claim of verified board-specific boot yet. Use SSID Mazda-CAN, password mazda-sniffer, browser http://192.168.4.1. First boot should be stopped (no CAN driver active).

See repository README for bench wiring and safety checks. Never power from OBD pin 16 directly.
