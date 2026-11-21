#ifndef ILI9341_H
#define ILI9341_H

#include "main.h"   /* HAL + TFT_CS / TFT_DC / TFT_RST pin labels from CubeMX */

/* Landscape orientation (MADCTL = 0x28). Swap to 240x320 + MADCTL 0x48 for portrait. */
#define ILI_W 320
#define ILI_H 240

/* RGB565 colors */
#define COLOR_BLACK   0x0000
#define COLOR_WHITE   0xFFFF
#define COLOR_RED     0xF800
#define COLOR_GREEN   0x07E0
#define COLOR_BLUE    0x001F
#define COLOR_YELLOW  0xFFE0
#define COLOR_GRAY    0x7BEF
#define COLOR_DGRAY   0x2104

void ILI9341_Init(SPI_HandleTypeDef *hspi);
void ILI9341_FillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
void ILI9341_FillScreen(uint16_t color);
void ILI9341_DrawPixel(int16_t x, int16_t y, uint16_t color);
void ILI9341_FillCircle(int16_t x0, int16_t y0, int16_t r, uint16_t color);

#endif
