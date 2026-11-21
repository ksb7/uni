#include "ili9341.h"

static SPI_HandleTypeDef *spi;

#define CS_LOW()   HAL_GPIO_WritePin(TFT_CS_GPIO_Port,  TFT_CS_Pin,  GPIO_PIN_RESET)
#define CS_HIGH()  HAL_GPIO_WritePin(TFT_CS_GPIO_Port,  TFT_CS_Pin,  GPIO_PIN_SET)
#define DC_CMD()   HAL_GPIO_WritePin(TFT_DC_GPIO_Port,  TFT_DC_Pin,  GPIO_PIN_RESET)
#define DC_DATA()  HAL_GPIO_WritePin(TFT_DC_GPIO_Port,  TFT_DC_Pin,  GPIO_PIN_SET)
#define RST_LOW()  HAL_GPIO_WritePin(TFT_RST_GPIO_Port, TFT_RST_Pin, GPIO_PIN_RESET)
#define RST_HIGH() HAL_GPIO_WritePin(TFT_RST_GPIO_Port, TFT_RST_Pin, GPIO_PIN_SET)

static void write_cmd(uint8_t cmd)
{
    DC_CMD();
    CS_LOW();
    HAL_SPI_Transmit(spi, &cmd, 1, HAL_MAX_DELAY);
    CS_HIGH();
}

static void write_data(const uint8_t *data, uint16_t len)
{
    DC_DATA();
    CS_LOW();
    HAL_SPI_Transmit(spi, (uint8_t *)data, len, HAL_MAX_DELAY);
    CS_HIGH();
}

static void cmd_data(uint8_t cmd, const uint8_t *data, uint16_t len)
{
    write_cmd(cmd);
    if (len) write_data(data, len);
}

static void set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    uint8_t col[4] = { x0 >> 8, x0 & 0xFF, x1 >> 8, x1 & 0xFF };
    uint8_t row[4] = { y0 >> 8, y0 & 0xFF, y1 >> 8, y1 & 0xFF };
    cmd_data(0x2A, col, 4);   /* column address set */
    cmd_data(0x2B, row, 4);   /* page address set   */
    write_cmd(0x2C);          /* memory write       */
}

void ILI9341_Init(SPI_HandleTypeDef *hspi)
{
    spi = hspi;

    CS_HIGH();
    RST_HIGH();
    HAL_Delay(10);
    RST_LOW();
    HAL_Delay(20);
    RST_HIGH();
    HAL_Delay(150);

    write_cmd(0x01);          /* software reset */
    HAL_Delay(150);

    cmd_data(0xCF, (uint8_t[]){0x00, 0xC1, 0x30}, 3);
    cmd_data(0xED, (uint8_t[]){0x64, 0x03, 0x12, 0x81}, 4);
    cmd_data(0xE8, (uint8_t[]){0x85, 0x00, 0x78}, 3);
    cmd_data(0xCB, (uint8_t[]){0x39, 0x2C, 0x00, 0x34, 0x02}, 5);
    cmd_data(0xF7, (uint8_t[]){0x20}, 1);
    cmd_data(0xEA, (uint8_t[]){0x00, 0x00}, 2);
    cmd_data(0xC0, (uint8_t[]){0x23}, 1);               /* power control 1 */
    cmd_data(0xC1, (uint8_t[]){0x10}, 1);               /* power control 2 */
    cmd_data(0xC5, (uint8_t[]){0x3E, 0x28}, 2);         /* VCOM 1 */
    cmd_data(0xC7, (uint8_t[]){0x86}, 1);               /* VCOM 2 */
    cmd_data(0x36, (uint8_t[]){0x28}, 1);               /* MADCTL: landscape, BGR */
    cmd_data(0x3A, (uint8_t[]){0x55}, 1);               /* 16 bit / pixel (RGB565) */
    cmd_data(0xB1, (uint8_t[]){0x00, 0x18}, 2);         /* frame rate */
    cmd_data(0xB6, (uint8_t[]){0x08, 0x82, 0x27}, 3);   /* display function */
    cmd_data(0xF2, (uint8_t[]){0x00}, 1);               /* 3-gamma off */
    cmd_data(0x26, (uint8_t[]){0x01}, 1);               /* gamma curve 1 */
    cmd_data(0xE0, (uint8_t[]){0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08, 0x4E, 0xF1,
                               0x37, 0x07, 0x10, 0x03, 0x0E, 0x09, 0x00}, 15);
    cmd_data(0xE1, (uint8_t[]){0x00, 0x0E, 0x14, 0x03, 0x11, 0x07, 0x31, 0xC1,
                               0x48, 0x08, 0x0F, 0x0C, 0x31, 0x36, 0x0F}, 15);

    write_cmd(0x11);          /* sleep out */
    HAL_Delay(120);
    write_cmd(0x29);          /* display on */
    HAL_Delay(20);
}

void ILI9341_FillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color)
{
    /* clip to screen */
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > ILI_W) w = ILI_W - x;
    if (y + h > ILI_H) h = ILI_H - y;
    if (w <= 0 || h <= 0) return;

    set_window(x, y, x + w - 1, y + h - 1);

    uint8_t buf[512];
    for (uint16_t i = 0; i < sizeof(buf); i += 2) {
        buf[i]     = color >> 8;
        buf[i + 1] = color & 0xFF;
    }

    uint32_t remaining = (uint32_t)w * h * 2;   /* bytes */
    DC_DATA();
    CS_LOW();
    while (remaining) {
        uint16_t n = remaining > sizeof(buf) ? sizeof(buf) : (uint16_t)remaining;
        HAL_SPI_Transmit(spi, buf, n, HAL_MAX_DELAY);
        remaining -= n;
    }
    CS_HIGH();
}

void ILI9341_FillScreen(uint16_t color)
{
    ILI9341_FillRect(0, 0, ILI_W, ILI_H, color);
}

void ILI9341_DrawPixel(int16_t x, int16_t y, uint16_t color)
{
    ILI9341_FillRect(x, y, 1, 1, color);
}

void ILI9341_FillCircle(int16_t x0, int16_t y0, int16_t r, uint16_t color)
{
    for (int16_t dy = -r; dy <= r; dy++) {
        int16_t dx = r;
        while (dx * dx + dy * dy > r * r) dx--;
        ILI9341_FillRect(x0 - dx, y0 + dy, 2 * dx + 1, 1, color);
    }
}
