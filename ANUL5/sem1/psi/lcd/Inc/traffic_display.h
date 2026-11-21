#ifndef TRAFFIC_DISPLAY_H
#define TRAFFIC_DISPLAY_H

/* Call once after ILI9341_Init() */
void Traffic_Init(void);

/* Call repeatedly from the main loop (non-blocking) */
void Traffic_Update(void);

#endif
