#pragma once
#include "bsp/uart.h"

#define FRAME_HEAD (0x55)
#define FRAME_END (0xFF)

typedef enum
{
    TJC_IDLE,
    TJC_CMD,
    TJC_DATA,
    TJC_END
} TJCParseState;
extern TJCParseState tjc_parse_state;
extern uint8_t tjc_data_parse_idx;
extern uint8_t tjc_parse_cmd;
extern uint32_t tjc_parse_data;
extern uint8_t frame_end_cnt;

typedef void (*VoidFunc)(void);
typedef void (*Uint8Func)(uint8_t data);
typedef void (*Uint32Func)(uint32_t data);

extern Uint8Func on_horizontal_switch;
extern Uint8Func on_vertical_switch;
extern VoidFunc on_save_wave;
extern VoidFunc on_load_wave;
extern VoidFunc on_single_trigger;
extern VoidFunc on_exit_single_mode;
extern Uint32Func on_adjust_trig_level;
extern VoidFunc on_should_send_points;
extern VoidFunc on_end_send_points;

extern bool is_uart_busy;
extern volatile bool should_send_oneshot_cmd;

void tjc_parse_uart(uint8_t data);
void tjc_update();
