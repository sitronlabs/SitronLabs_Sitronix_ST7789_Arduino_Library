/* Self header */
#include "st7789.h"

#include <string.h>

/**
 * @brief Initialize the ST7789 display over SPI (4-line serial interface I).
 *
 * @param[in] spi_library Reference to the SPIClass instance to use.
 * @param[in] spi_speed   SPI clock speed in Hz (max 62.5 MHz).
 * @param[in] pin_cs      Chip select GPIO pin.
 * @param[in] pin_dc      Data/command (A0) GPIO pin.
 * @param[in] pin_res     Hardware reset GPIO pin.
 * @param[in] buffer      Pointer to a caller-allocated RGB565 framebuffer.
 *                        Must be at least (width * height * 2) bytes.
 * @return 0 on success, -EINVAL on invalid parameters, -EIO on communication failure.
 */
int st7789::setup(SPIClass& spi_library, const int spi_speed, const int pin_cs, const int pin_dc, const int pin_res, uint8_t* const buffer) {

    /* Validate SPI speed against datasheet maximum */
    if (spi_speed > 62500000) {
        return -EINVAL;
    }

    /* Save parameters */
    m_spi_library = &spi_library;
    m_spi_settings = SPISettings(spi_speed, MSBFIRST, SPI_MODE0);
    m_pin_cs = pin_cs;
    m_pin_dc = pin_dc;
    m_buffer = buffer;

    /* Configure GPIO pins */
    digitalWrite(m_pin_cs, HIGH);
    pinMode(m_pin_cs, OUTPUT);
    pinMode(m_pin_dc, OUTPUT);

    /* Perform hardware reset */
    pinMode(pin_res, OUTPUT);
    digitalWrite(pin_res, LOW);
    delay(10);
    digitalWrite(pin_res, HIGH);
    delay(10);

    /*
     * Compute column/row offsets.
     * The ST7789 has a 240x320 internal RAM. Panels with fewer visible pixels
     * are windowed subsets, and we need offsets to address the correct region.
     * This logic matches the Adafruit ST7789 library's approach.
     */
    if (m_panel_width == 240 && m_panel_height == 240) {
        /* 240x240 panel: right-justified in the 240x320 RAM */
        m_colstart = m_colstart2 = 0;
        m_rowstart = (uint8_t)(m_ram_height - m_panel_height);
        m_rowstart2 = 0;
    } else if (m_panel_width == 135 && m_panel_height == 240) {
        /* 135x240 panel: centered, but odd width needs different left/right offsets */
        m_rowstart = m_rowstart2 = (uint8_t)((m_ram_height - m_panel_height) / 2);
        m_colstart = (uint8_t)((m_ram_width - m_panel_width + 1) / 2);
        m_colstart2 = (uint8_t)((m_ram_width - m_panel_width) / 2);
    } else {
        /* General case (172x320, 240x320, etc.): centered in the 240x320 RAM */
        m_rowstart = m_rowstart2 = (uint8_t)((m_ram_height - m_panel_height) / 2);
        m_colstart = m_colstart2 = (uint8_t)((m_ram_width - m_panel_width) / 2);
    }

    /* Send initialization sequence */
    int res = 0;

    /* Software reset */
    res |= command_send(COMMAND_SWRESET);
    delay(120);

    /* Sleep out */
    res |= command_send(COMMAND_SLPOUT);
    delay(120);

    /* Display inversion on (required for correct colors on ST7789) */
    res |= command_send(COMMAND_INVON);

    /* Color mode: 16-bit/pixel (RGB565) */
    uint8_t colmod_param = 0x55;
    res |= command_send(COMMAND_COLMOD, &colmod_param, 1);
    delay(10);

    /* Initial memory access direction */
    uint8_t madctl_param = MADCTL_MX | MADCTL_MY | MADCTL_RGB;
    res |= command_send(COMMAND_MADCTL, &madctl_param, 1);

    /* Set initial column address range to full RAM width */
    uint8_t caset_params[4] = {0x00, 0x00, 0x00, (uint8_t)m_ram_width};
    res |= command_send(COMMAND_CASET, caset_params, 4);

    /* Set initial row address range to full RAM height */
    uint8_t raset_params[4] = {0x00, 0x00, (uint8_t)(m_ram_height >> 8), (uint8_t)(m_ram_height & 0xFF)};
    res |= command_send(COMMAND_RASET, raset_params, 4);

    /* Normal display mode on */
    res |= command_send(COMMAND_NORON);
    delay(10);

    /* Display on */
    res |= command_send(COMMAND_DISPON);
    delay(10);

    if (res != 0) {
        return -EIO;
    }

    /* Clear framebuffer and set initial rotation */
    clear();
    setRotation(0);

    return 0;
}

/**
 * @brief Check whether the display is present.
 *
 * In SPI 4-wire mode there is no way to read back from the device,
 * so this always returns true.
 *
 * @return true (always).
 */
bool st7789::detect(void) {
    return true;
}

/**
 * @brief Set the backlight brightness via the WRDISBV register.
 *
 * @param[in] ratio Brightness from 0.0 (off) to 1.0 (full).
 * @return 0 on success, -EINVAL if ratio is out of range.
 */
int st7789::brightness_set(const float ratio) {
    if (ratio < 0 || ratio > 1) {
        return -EINVAL;
    }
    uint8_t brightness = (uint8_t)(ratio * 255);
    return command_send(COMMAND_WRDISBV, &brightness, 1);
}

/**
 * @brief Enable or disable color inversion.
 *
 * @param[in] inverted true to enable inversion, false for normal.
 * @return 0 on success, negative errno on failure.
 */
int st7789::inverted_set(const bool inverted) {
    return command_send(inverted ? COMMAND_INVON : COMMAND_INVOFF);
}

/**
 * @brief Adafruit_GFX-compatible inversion toggle.
 *
 * @param[in] i true to invert, false for normal.
 */
void st7789::invertDisplay(bool i) {
    inverted_set(i);
}

/**
 * @brief Clear the local framebuffer to black (all zeros).
 *
 * @return 0 on success, -EINVAL if buffer is not allocated.
 */
int st7789::clear(void) {
    if (m_buffer == NULL) {
        return -EINVAL;
    }
    memset(m_buffer, 0, (size_t)_width * (size_t)_height * 2);
    return 0;
}

/**
 * @brief Fill the entire framebuffer with a solid color.
 *
 * Uses memset when possible (for colors where both bytes are identical,
 * e.g. 0x0000 and 0xFFFF), otherwise fills pixel-by-pixel directly
 * into the buffer, bypassing the drawPixel virtual call overhead.
 *
 * @param[in] color RGB565 color value.
 */
void st7789::fillScreen(uint16_t color) {
    if (m_buffer == NULL) {
        return;
    }
    uint32_t total_bytes = (uint32_t)_width * (uint32_t)_height * 2;
    uint8_t hi = (color >> 8) & 0xFF;
    uint8_t lo = color & 0xFF;
    if (hi == lo) {
        memset(m_buffer, hi, total_bytes);
    } else {
        for (uint32_t i = 0; i < total_bytes; i += 2) {
            m_buffer[i] = hi;
            m_buffer[i + 1] = lo;
        }
    }
}

/**
 * @brief Set a single pixel in the local framebuffer.
 *
 * Coordinates are in the current rotation's coordinate system.
 * The color is stored in big-endian RGB565 format (MSB first).
 *
 * @param[in] x     X coordinate.
 * @param[in] y     Y coordinate.
 * @param[in] color RGB565 color value.
 * @return 0 on success, -EINVAL if out of bounds or not initialized.
 */
int st7789::pixel_set(const size_t x, const size_t y, const uint16_t color) {
    if (m_buffer == NULL) {
        return -EINVAL;
    }

    /* Bounds check against the current (rotated) dimensions */
    if (x >= (size_t)_width || y >= (size_t)_height) {
        return -EINVAL;
    }

    /* Store in logical (rotated) order; MADCTL handles physical mapping */
    size_t index = (y * (size_t)_width + x) * 2;
    m_buffer[index] = (color >> 8) & 0xFF;
    m_buffer[index + 1] = color & 0xFF;

    return 0;
}

/**
 * @brief Adafruit_GFX drawPixel implementation.
 *
 * @param[in] x     X coordinate (in current rotation).
 * @param[in] y     Y coordinate (in current rotation).
 * @param[in] color RGB565 color value.
 */
void st7789::drawPixel(int16_t x, int16_t y, uint16_t color) {
    pixel_set(x, y, color);
}

/**
 * @brief Fill a rectangle directly into the framebuffer.
 *
 * Writes pixels directly to the buffer for each position in the rectangle.
 *
 * @param[in] x     Top-left X coordinate (in current rotation).
 * @param[in] y     Top-left Y coordinate (in current rotation).
 * @param[in] w     Width in pixels.
 * @param[in] h     Height in pixels.
 * @param[in] color RGB565 color value.
 */
void st7789::fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
    if (m_buffer == NULL || w <= 0 || h <= 0) return;
    for (int16_t j = 0; j < h; j++) {
        for (int16_t i = 0; i < w; i++) {
            pixel_set(x + i, y + j, color);
        }
    }
}

/**
 * @brief Draw a horizontal line directly into the framebuffer.
 *
 * Clips to display bounds and writes pixels directly to the buffer.
 *
 * @param[in] x     Starting X coordinate (in current rotation).
 * @param[in] y     Y coordinate (in current rotation).
 * @param[in] w     Width in pixels.
 * @param[in] color RGB565 color value.
 */
void st7789::drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) {
    if (m_buffer == NULL || w <= 0) return;
    for (int16_t i = 0; i < w; i++) {
        pixel_set(x + i, y, color);
    }
}

/**
 * @brief Draw a vertical line directly into the framebuffer.
 *
 * Clips to display bounds and writes pixels directly to the buffer.
 *
 * @param[in] x     X coordinate (in current rotation).
 * @param[in] y     Starting Y coordinate (in current rotation).
 * @param[in] h     Height in pixels.
 * @param[in] color RGB565 color value.
 */
void st7789::drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) {
    if (m_buffer == NULL || h <= 0) return;
    for (int16_t i = 0; i < h; i++) {
        pixel_set(x, y + i, color);
    }
}

/**
 * @brief Set display rotation and update MADCTL register.
 *
 * Updates the active column/row offsets (m_xstart, m_ystart) so that
 * setAddrWindow-style addressing maps correctly to the visible area
 * within the ST7789's 240x320 internal RAM.
 *
 * @param[in] r Rotation value: 0 (0°), 1 (90°), 2 (180°), 3 (270°).
 */
void st7789::setRotation(uint8_t r) {
    Adafruit_GFX::setRotation(r);

    uint8_t madctl = 0x00;

    switch (rotation) {
        case 0:
            madctl = MADCTL_MX | MADCTL_MY | MADCTL_RGB;
            m_xstart = m_colstart;
            m_ystart = m_rowstart;
            break;
        case 1:
            madctl = MADCTL_MY | MADCTL_MV | MADCTL_RGB;
            m_xstart = m_rowstart;
            m_ystart = m_colstart2;
            break;
        case 2:
            madctl = MADCTL_RGB;
            m_xstart = m_colstart2;
            m_ystart = m_rowstart2;
            break;
        case 3:
            madctl = MADCTL_MX | MADCTL_MV | MADCTL_RGB;
            m_xstart = m_rowstart2;
            m_ystart = m_colstart;
            break;
    }

    command_send(COMMAND_MADCTL, &madctl, 1);
}

/**
 * @brief Flush the entire framebuffer to the display in a single SPI transaction.
 *
 * Sets the address window to cover the full visible panel area (with appropriate
 * column/row offsets for the current rotation), then sends the entire buffer
 * as a bulk SPI transfer.
 *
 * @return 0 on success, -EINVAL if not initialized, negative errno on SPI error.
 */
int st7789::display(void) {
    int res;

    if (m_buffer == NULL || m_spi_library == NULL) {
        return -EINVAL;
    }

    /*
     * The address window uses the panel dimensions as seen after rotation:
     * - Rotations 0 and 2: width = m_panel_width, height = m_panel_height
     * - Rotations 1 and 3: width = m_panel_height, height = m_panel_width
     * But since MADCTL handles the row/column swap in hardware, we always
     * address in the rotated coordinate system using _width and _height
     * from Adafruit_GFX (set by setRotation).
     */
    uint16_t addr_w = _width;
    uint16_t addr_h = _height;

    /* Set column address (CASET) with offset */
    uint8_t caset_params[4];
    caset_params[0] = (m_xstart) >> 8;
    caset_params[1] = (m_xstart) & 0xFF;
    caset_params[2] = (m_xstart + addr_w - 1) >> 8;
    caset_params[3] = (m_xstart + addr_w - 1) & 0xFF;
    res = command_send(COMMAND_CASET, caset_params, 4);
    if (res != 0) return res;

    /* Set row address (RASET) with offset */
    uint8_t raset_params[4];
    raset_params[0] = (m_ystart) >> 8;
    raset_params[1] = (m_ystart) & 0xFF;
    raset_params[2] = (m_ystart + addr_h - 1) >> 8;
    raset_params[3] = (m_ystart + addr_h - 1) & 0xFF;
    res = command_send(COMMAND_RASET, raset_params, 4);
    if (res != 0) return res;

    /* Memory write command */
    res = command_send(COMMAND_RAMWR);
    if (res != 0) return res;

    /* Send entire framebuffer as bulk data */
    res = data_send(m_buffer, (size_t)addr_w * (size_t)addr_h * 2);
    if (res != 0) return res;

    return 0;
}

/**
 * @brief Send a command byte (no parameters).
 *
 * Drives DC low for command mode, then sends the byte over SPI.
 *
 * @param[in] command Command byte.
 * @return 0 on success, -EINVAL if SPI not configured.
 */
int st7789::command_send(const uint8_t command) {
    if (m_spi_library == NULL) {
        return -EINVAL;
    }
    digitalWrite(m_pin_dc, LOW);
    m_spi_library->beginTransaction(m_spi_settings);
    digitalWrite(m_pin_cs, LOW);
    m_spi_library->transfer(command);
    digitalWrite(m_pin_cs, HIGH);
    m_spi_library->endTransaction();
    return 0;
}

/**
 * @brief Send a command byte followed by parameter bytes.
 *
 * The command is sent with DC low, then parameters are sent with DC high,
 * all within a single CS assertion.
 *
 * @param[in] command    Command byte.
 * @param[in] parameters Parameter byte array (may be NULL if length is 0).
 * @param[in] length     Number of parameter bytes.
 * @return 0 on success, -EINVAL if SPI not configured.
 */
int st7789::command_send(const uint8_t command, const uint8_t* parameters, const size_t length) {
    if (m_spi_library == NULL) {
        return -EINVAL;
    }

    m_spi_library->beginTransaction(m_spi_settings);
    digitalWrite(m_pin_cs, LOW);

    /* Send command byte with DC low */
    digitalWrite(m_pin_dc, LOW);
    m_spi_library->transfer(command);

    /* Send parameter bytes with DC high, keeping CS asserted */
    if (length > 0 && parameters != NULL) {
        digitalWrite(m_pin_dc, HIGH);
        for (size_t i = 0; i < length; i++) {
            m_spi_library->transfer(parameters[i]);
        }
    }

    digitalWrite(m_pin_cs, HIGH);
    m_spi_library->endTransaction();
    return 0;
}

/**
 * @brief Send a single data byte with DC high.
 *
 * @param[in] data Data byte to send.
 * @return 0 on success, -EINVAL if SPI not configured.
 */
int st7789::data_send(const uint8_t data) {
    if (m_spi_library == NULL) {
        return -EINVAL;
    }
    digitalWrite(m_pin_dc, HIGH);
    m_spi_library->beginTransaction(m_spi_settings);
    digitalWrite(m_pin_cs, LOW);
    m_spi_library->transfer(data);
    digitalWrite(m_pin_cs, HIGH);
    m_spi_library->endTransaction();
    return 0;
}

/**
 * @brief Send a block of data bytes using bulk SPI transfer.
 *
 * Uses SPIClass::writeBytes() on ESP32 for a true TX-only DMA transfer
 * that does not overwrite the source buffer. On other platforms, falls
 * back to byte-by-byte transfer.
 *
 * @param[in] data   Pointer to the data buffer.
 * @param[in] length Number of bytes to send.
 * @return 0 on success, -EINVAL if SPI not configured.
 */
int st7789::data_send(const uint8_t* const data, const size_t length) {
    if (m_spi_library == NULL) {
        return -EINVAL;
    }
    digitalWrite(m_pin_dc, HIGH);
    m_spi_library->beginTransaction(m_spi_settings);
    digitalWrite(m_pin_cs, LOW);

#if defined(ESP32) || defined(ESP8266)
    /* ESP32/ESP8266 SPIClass has writeBytes() which is TX-only and does not
     * clobber the source buffer, unlike transfer(buf, len). */
    m_spi_library->writeBytes(data, length);
#else
    for (size_t i = 0; i < length; i++) {
        m_spi_library->transfer(data[i]);
    }
#endif

    digitalWrite(m_pin_cs, HIGH);
    m_spi_library->endTransaction();
    return 0;
}

