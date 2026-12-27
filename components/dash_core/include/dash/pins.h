// The only file with pin numbers. Source: BRIEF.md section 3 (follows the copper).
#pragma once

namespace dash::pin {
// 8080 panel bus, ILI9488
inline constexpr int LCD_D[8] = {33, 32, 31, 30, 29, 28, 27, 26};
inline constexpr int LCD_RST = 53, LCD_WR = 52, LCD_DC = 51, LCD_CS = 50, LCD_TE = 49;
// Lamp and backlight driver PCA9955B, I2C0 at 1 MHz
inline constexpr int LAMP_SDA = 34, LAMP_SCL = 0;
// Button pod MCP23017, I2C1 at 100 kHz
inline constexpr int POD_SDA = 4, POD_SCL = 5;
// Shared SPI2: IMU and microSD
inline constexpr int SPI_MOSI = 8, SPI_SCLK = 9, SPI_MISO = 10;
inline constexpr int IMU_CS = 7, IMU_INT1 = 13;
inline constexpr int SD_CS = 11, SD_DETECT = 1;  // detect: low = card in
// GPS UART, seen from the P4
inline constexpr int GPS_RX = 2, GPS_TX = 3;
// Bike signals
inline constexpr int TACH = 21, WHEEL_FRONT = 22, WHEEL_REAR = 23;
inline constexpr int NEUTRAL = 12;  // low = neutral
inline constexpr int SUPPLY_ADC = 20;  // ADC1 channel 4
// Never touch: 6, 14-19, 24/25 (USB), 35-48, 54.
}  // namespace dash::pin

namespace dash::i2c_addr {
inline constexpr int LAMPS = 0x15, POD = 0x20;
}
