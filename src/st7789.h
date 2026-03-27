#ifndef ST7789_H
#define ST7789_H

/* Arduino libraries */
#include <Adafruit_GFX.h>
#include <Arduino.h>
#include <SPI.h>

/* C/C++ libraries */
#include <errno.h>
#include <stdint.h>

/**
 * @brief Buffered display driver for TFT panels based on the Sitronix ST7789 controller.
 *
 * This class extends Adafruit_GFX to provide a framebuffered drawing surface.
 * All Adafruit_GFX drawing operations (text, shapes, bitmaps, etc.) write into
 * an in-memory RGB565 buffer. Call display() to flush the entire buffer to the
 * panel in a single SPI transaction.
 *
 * The ST7789 controller has an internal 240x320 pixel RAM. Panels that expose
 * fewer pixels (e.g. 240x240, 172x320, 135x240) are windowed subsets of that
 * RAM, and this driver handles the column/row offsets automatically for all
 * four rotation values.
 *
 * Only the "4-line serial interface I" (SPI with separate DC pin) is supported:
 *   - SCLK: SPI clock
 *   - MOSI (SI): SPI data in
 *   - CS: chip select (directly driven, active low)
 *   - DC (A0): data/command select
 *   - RES: hardware reset
 *
 * @note The caller is responsible for allocating the framebuffer and passing it
 *       to setup(). The buffer must be at least (width * height * 2) bytes,
 *       where width and height are the visible panel dimensions in pixels and
 *       each pixel is stored in RGB565 format (2 bytes, big-endian / MSB first).
 *       On ESP32 with PSRAM, allocating the buffer in PSRAM is recommended.
 */
class st7789 : public Adafruit_GFX {

   public:
    /**
     * @brief Construct a new st7789 driver instance.
     *
     * @param[in] width  Visible panel width in pixels (native orientation, before rotation).
     * @param[in] height Visible panel height in pixels (native orientation, before rotation).
     */
    st7789(int width, int height) : Adafruit_GFX(width, height), m_panel_width(width), m_panel_height(height) {}

    /**
     * @brief Initialize the display hardware over SPI (4-line serial interface I).
     *
     * Performs a hardware reset, configures the ST7789 for RGB565 color mode,
     * clears the local framebuffer, and turns on the display.
     *
     * @param[in] spi_library Reference to the SPIClass instance to use.
     * @param[in] spi_speed   SPI clock speed in Hz (maximum 62.5 MHz per datasheet).
     * @param[in] pin_cs      GPIO pin connected to the chip select (directly driven).
     * @param[in] pin_dc      GPIO pin connected to the data/command (A0) pin.
     * @param[in] pin_res     GPIO pin connected to the hardware reset pin.
     * @param[in] buffer      Pointer to a caller-allocated framebuffer. Must be at least
     *                        (width * height * 2) bytes for RGB565 pixel data.
     * @return 0 on success, negative errno on failure.
     */
    int setup(SPIClass& spi_library, const int spi_speed, const int pin_cs, const int pin_dc, const int pin_res, uint8_t* const buffer);

    /**
     * @brief Check whether the display is present on the bus.
     *
     * @note SPI is write-only on the ST7789 in 4-wire mode, so this always returns true.
     * @return true (always, for SPI interface).
     */
    bool detect(void);

    /**
     * @brief Set the display backlight brightness via the WRDISBV register.
     *
     * @param[in] ratio Brightness level from 0.0 (off) to 1.0 (full brightness).
     * @return 0 on success, -EINVAL if ratio is out of range.
     */
    int brightness_set(const float ratio);

    /**
     * @brief Enable or disable display color inversion.
     *
     * @param[in] inverted true to invert colors, false for normal.
     * @return 0 on success, negative errno on failure.
     */
    int inverted_set(const bool inverted);

    /**
     * @brief Adafruit_GFX-compatible inversion toggle.
     *
     * @param[in] i true to invert, false for normal.
     */
    void invertDisplay(bool i);

    /**
     * @brief Clear the local framebuffer to black (all zeros).
     *
     * @note Does not update the display; call display() afterwards.
     * @return 0 on success, -EINVAL if not initialized.
     */
    int clear(void);

    /**
     * @brief Fill the entire framebuffer with a solid color.
     *
     * Overrides Adafruit_GFX::fillScreen for efficiency: uses memset for
     * black (0x0000) and white (0xFFFF), and a direct loop for other colors,
     * avoiding per-pixel drawPixel overhead.
     *
     * @param[in] color RGB565 color value.
     */
    void fillScreen(uint16_t color);

    /**
     * @brief Set a single pixel in the local framebuffer.
     *
     * Coordinates are in the current rotation's coordinate system.
     *
     * @param[in] x     X coordinate.
     * @param[in] y     Y coordinate.
     * @param[in] color RGB565 color value.
     * @return 0 on success, -EINVAL if coordinates are out of bounds or not initialized.
     */
    int pixel_set(const size_t x, const size_t y, const uint16_t color);

    /**
     * @brief Fill a rectangle directly into the framebuffer.
     *
     * @param[in] x     Top-left X coordinate.
     * @param[in] y     Top-left Y coordinate.
     * @param[in] w     Width in pixels.
     * @param[in] h     Height in pixels.
     * @param[in] color RGB565 color value.
     */
    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);

    /**
     * @brief Draw a horizontal line directly into the framebuffer.
     *
     * Overrides Adafruit_GFX::drawFastHLine for better performance by
     * writing directly to the buffer instead of per-pixel drawPixel calls.
     *
     * @param[in] x     Starting X coordinate.
     * @param[in] y     Y coordinate.
     * @param[in] w     Width (number of pixels).
     * @param[in] color RGB565 color value.
     */
    void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color);

    /**
     * @brief Draw a vertical line directly into the framebuffer.
     *
     * @param[in] x     X coordinate.
     * @param[in] y     Starting Y coordinate.
     * @param[in] h     Height (number of pixels).
     * @param[in] color RGB565 color value.
     */
    void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color);

    /**
     * @brief Adafruit_GFX virtual drawPixel implementation.
     *
     * Writes to the local framebuffer. Call display() to push to hardware.
     *
     * @param[in] x     X coordinate (in current rotation).
     * @param[in] y     Y coordinate (in current rotation).
     * @param[in] color RGB565 color value.
     */
    void drawPixel(int16_t x, int16_t y, uint16_t color);

    /**
     * @brief Set the display rotation and update the MADCTL register.
     *
     * Also updates the internal column/row offsets so the visible window
     * maps correctly within the ST7789's 240x320 internal RAM.
     *
     * @param[in] r Rotation value: 0, 1, 2, or 3 (0°, 90°, 180°, 270°).
     */
    void setRotation(uint8_t r);

    /**
     * @brief Flush the entire local framebuffer to the display.
     *
     * Sends the complete buffer in a single SPI transaction using a bulk
     * transfer, which is dramatically faster than per-pixel writes.
     *
     * @return 0 on success, negative errno on failure.
     */
    int display(void);

    /**
     * @brief ST7789 command register addresses.
     */
    enum command {
        COMMAND_NOP = 0x00,
        COMMAND_SWRESET = 0x01,
        COMMAND_RDDID = 0x04,
        COMMAND_RDDST = 0x09,
        COMMAND_RDDPM = 0x0A,
        COMMAND_RDDMADCTL = 0x0B,
        COMMAND_RDDCOLMOD = 0x0C,
        COMMAND_RDDIM = 0x0D,
        COMMAND_RDDSM = 0x0E,
        COMMAND_SLPIN = 0x10,
        COMMAND_SLPOUT = 0x11,
        COMMAND_PTLON = 0x12,
        COMMAND_NORON = 0x13,
        COMMAND_INVOFF = 0x20,
        COMMAND_INVON = 0x21,
        COMMAND_DISPOFF = 0x28,
        COMMAND_DISPON = 0x29,
        COMMAND_CASET = 0x2A,
        COMMAND_RASET = 0x2B,
        COMMAND_RAMWR = 0x2C,
        COMMAND_RAMRD = 0x2E,
        COMMAND_PTLAR = 0x30,
        COMMAND_COLMOD = 0x3A,
        COMMAND_WRMEMC = 0x3C,
        COMMAND_RDMEMC = 0x3E,
        COMMAND_MADCTL = 0x36,
        COMMAND_VSCSAD = 0x37,
        COMMAND_IDMOFF = 0x38,
        COMMAND_IDMON = 0x39,
        COMMAND_WRDISBV = 0x51,
        COMMAND_RDDISBV = 0x52,
        COMMAND_WRCTRLD = 0x53,
        COMMAND_RDCTRLD = 0x54,
        COMMAND_WRCACE = 0x55,
        COMMAND_RDCABC = 0x56,
        COMMAND_WRCABCMB = 0x5E,
        COMMAND_RDCABCMB = 0x5F,
        COMMAND_RDABCSDR = 0x68,
        COMMAND_RDID1 = 0xDA,
        COMMAND_RDID2 = 0xDB,
        COMMAND_RDID3 = 0xDC,
    };

    /**
     * @brief MADCTL bit flags for memory access control.
     */
    static constexpr uint8_t MADCTL_MY = 0x80;   ///< Row address order (bottom-to-top)
    static constexpr uint8_t MADCTL_MX = 0x40;   ///< Column address order (right-to-left)
    static constexpr uint8_t MADCTL_MV = 0x20;   ///< Row/column exchange
    static constexpr uint8_t MADCTL_ML = 0x10;   ///< Vertical refresh order
    static constexpr uint8_t MADCTL_RGB = 0x00;  ///< RGB color order
    static constexpr uint8_t MADCTL_BGR = 0x08;  ///< BGR color order

   protected:
    /**
     * @brief Send a command byte (no parameters) to the ST7789.
     *
     * @param[in] command Command byte to send.
     * @return 0 on success, -EINVAL if interface not configured.
     */
    int command_send(const uint8_t command);

    /**
     * @brief Send a command byte followed by parameter bytes.
     *
     * @param[in] command    Command byte to send.
     * @param[in] parameters Pointer to parameter byte array.
     * @param[in] length     Number of parameter bytes.
     * @return 0 on success, -EINVAL if interface not configured.
     */
    int command_send(const uint8_t command, const uint8_t* parameters, const size_t length);

    /**
     * @brief Send a single data byte to the ST7789.
     *
     * @param[in] data Data byte to send.
     * @return 0 on success, -EINVAL if interface not configured.
     */
    int data_send(const uint8_t data);

    /**
     * @brief Send a block of data bytes to the ST7789 using bulk SPI transfer.
     *
     * @param[in] data   Pointer to the data buffer.
     * @param[in] length Number of bytes to send.
     * @return 0 on success, -EINVAL if interface not configured.
     */
    int data_send(const uint8_t* const data, const size_t length);

    /** @brief Internal RAM width of the ST7789 controller (always 240). */
    static constexpr size_t m_ram_width = 240;
    /** @brief Internal RAM height of the ST7789 controller (always 320). */
    static constexpr size_t m_ram_height = 320;

    size_t m_panel_width;   ///< Visible panel width in native orientation.
    size_t m_panel_height;  ///< Visible panel height in native orientation.

    uint8_t m_colstart = 0;   ///< Column offset for rotation 0.
    uint8_t m_rowstart = 0;   ///< Row offset for rotation 0.
    uint8_t m_colstart2 = 0;  ///< Column offset for rotation 2 (may differ for odd-width panels).
    uint8_t m_rowstart2 = 0;  ///< Row offset for rotation 2.
    uint8_t m_xstart = 0;     ///< Active column offset for current rotation.
    uint8_t m_ystart = 0;     ///< Active row offset for current rotation.

    SPIClass* m_spi_library = NULL;
    SPISettings m_spi_settings;
    int m_pin_cs = 0;
    int m_pin_dc = 0;
    uint8_t* m_buffer = NULL;

};

#endif
