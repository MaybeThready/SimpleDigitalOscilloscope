#include "tjc.h"
#include "bsp/uart.h"

TJCParseState tjc_parse_state = TJC_IDLE;
uint8_t tjc_data_parse_idx = 0;
uint8_t tjc_parse_cmd = 0;
uint32_t tjc_parse_data = 0;

volatile uint8_t tjc_horizontal_data = 0;
volatile uint8_t tjc_vertical_data = 0;
volatile uint32_t tjc_trig_level_data = 0;

uint8_t frame_end_cnt = 0;

Uint8Func on_horizontal_switch = NULL;
Uint8Func on_vertical_switch = NULL;
VoidFunc on_save_wave = NULL;
VoidFunc on_load_wave = NULL;
VoidFunc on_single_trigger = NULL;
VoidFunc on_exit_single_mode = NULL;
Uint32Func on_adjust_trig_level = NULL;
VoidFunc on_should_send_points = NULL;
VoidFunc on_end_send_points = NULL;

volatile bool horizontal_switch_flag = false;
volatile bool vertical_switch_flag = false;
volatile bool save_wave_flag = false;
volatile bool load_wave_flag = false;
volatile bool single_trigger_flag = false;
volatile bool exit_single_mode_flag = false;
volatile bool adjust_trig_level_flag = false;
volatile bool should_send_points_flag = false;
volatile bool end_send_points_flag = false;

bool is_uart_busy = false;
volatile bool should_send_oneshot_cmd = false;

void tjc_parse_uart(uint8_t data)
{
    switch (tjc_parse_state)
    {
    case TJC_IDLE:
        if (data == FRAME_HEAD)
        {
            tjc_parse_state = TJC_CMD;
        }
        else if (data == 0xFE)
        {
            tjc_parse_cmd = 0xFE;
            tjc_parse_state = TJC_END;
        }
        else if (data == 0xFD)
        {
            tjc_parse_cmd = 0xFD;
            tjc_parse_state = TJC_END;
        }
        else
        {
            tjc_parse_state = TJC_IDLE;
        }
        break;

    case TJC_CMD:
        switch (data)
        {
        case 0x03:  // 存储
        case 0x04:  // 读取
        case 0x05:  // 单步触发
        case 0x07:  // 退出单步触发
            tjc_parse_cmd = data;
            tjc_parse_state = TJC_END;
            break;

        case 0x01:  // 水平切换
        case 0x02:  // 垂直切换
            tjc_parse_cmd = data;
            tjc_parse_state = TJC_DATA;
            break;

        case 0x06:  // 调整触发电平
            tjc_parse_cmd = data;
            tjc_parse_state = TJC_DATA;
            tjc_data_parse_idx = 0;
            break;

        default:
            tjc_parse_state = TJC_IDLE;
            break;
        }
        break;

    case TJC_DATA:
        switch (tjc_parse_cmd)
        {
        case 0x01:
        case 0x02:
            if (data <= 0x02)
            {
                tjc_parse_data = data;
                tjc_parse_state = TJC_END;
            }
            else
            {
                tjc_parse_state = TJC_IDLE;
            }
            break;

        case 0x06:
            if (tjc_data_parse_idx == 0)
            {
                tjc_parse_data = data;
                tjc_data_parse_idx++;
            }
            else if (tjc_data_parse_idx == 1)
            {
                tjc_parse_data |= ((uint32_t)data << 8);
                tjc_parse_state = TJC_END;
            }
            else
            {
                tjc_parse_state = TJC_IDLE;
            }
            break;
        }
        break;

    case TJC_END:
        if (data == FRAME_END)
        {
            if (tjc_parse_cmd == 0xFE || tjc_parse_cmd == 0xFD)
            {
                frame_end_cnt++;
                if (frame_end_cnt >= 3)
                {
                    frame_end_cnt = 0;
                    if (tjc_parse_cmd == 0XFE)
                    {
                        should_send_points_flag = true;
                    }
                    else
                    {
                        end_send_points_flag = true;
                    }
                    tjc_parse_state = TJC_IDLE;
                    return;
                }
                else
                {
                    return;  // 等待更多的0xFF字节
                }
            }

            switch (tjc_parse_cmd)
            {
            case 0x01:  // 水平切换
                if (on_horizontal_switch)
                {
                    tjc_horizontal_data = (uint8_t)tjc_parse_data;
                    horizontal_switch_flag = true;
                    should_send_oneshot_cmd = true;
                }
                break;

            case 0x02:  // 垂直切换
                if (on_vertical_switch)
                {
                    tjc_vertical_data = (uint8_t)tjc_parse_data;
                    vertical_switch_flag = true;
                    should_send_oneshot_cmd = true;
                }
                break;

            case 0x03:  // 存储
                if (on_save_wave)
                {
                    save_wave_flag = true;
                    should_send_oneshot_cmd = true;
                }
                break;

            case 0x04:  // 读取
                if (on_load_wave)
                {
                    load_wave_flag = true;
                    should_send_oneshot_cmd = true;
                }
                break;

            case 0x05:  // 单步触发
                if (on_single_trigger)
                {
                    single_trigger_flag = true;
                    should_send_oneshot_cmd = true;
                }
                break;

            case 0x06:  // 调整触发电平
                if (on_adjust_trig_level)
                {
                    tjc_trig_level_data = tjc_parse_data;
                    adjust_trig_level_flag = true;
                    should_send_oneshot_cmd = true;
                }
                break;

            case 0x07:  // 退出单步触发
                if (on_exit_single_mode)
                {
                    exit_single_mode_flag = true;
                    should_send_oneshot_cmd = true;
                }
                break;

            default:
                break;
            }
        }
        frame_end_cnt = 0;
        tjc_parse_state = TJC_IDLE;
        break;

    default:
        break;
    }
}

void tjc_update()
{
    if (should_send_points_flag)
    {
        is_uart_busy = true;
        should_send_points_flag = false;
        if (on_should_send_points)
        {
            on_should_send_points();
        }
    }

    if (end_send_points_flag)
    {
        end_send_points_flag = false;
        if (on_end_send_points)
        {
            on_end_send_points();
        }
        is_uart_busy = false;
    }

    if (horizontal_switch_flag && !is_uart_busy)
    {
        horizontal_switch_flag = false;
        if (on_horizontal_switch)
        {
            on_horizontal_switch(tjc_horizontal_data);
        }
        should_send_oneshot_cmd = false;
    }

    if (vertical_switch_flag && !is_uart_busy)
    {
        vertical_switch_flag = false;
        if (on_vertical_switch)
        {
            on_vertical_switch(tjc_vertical_data);
        }
        should_send_oneshot_cmd = false;
    }

    if (save_wave_flag && !is_uart_busy)
    {
        save_wave_flag = false;
        if (on_save_wave)
        {
            on_save_wave();
        }
        should_send_oneshot_cmd = false;
    }

    if (load_wave_flag && !is_uart_busy)
    {
        load_wave_flag = false;
        if (on_load_wave)
        {
            on_load_wave();
        }
        should_send_oneshot_cmd = false;
    }

    if (single_trigger_flag && !is_uart_busy)
    {
        single_trigger_flag = false;
        if (on_single_trigger)
        {
            on_single_trigger();
        }
        should_send_oneshot_cmd = false;
    }

    if (exit_single_mode_flag && !is_uart_busy)
    {
        exit_single_mode_flag = false;
        if (on_exit_single_mode)
        {
            on_exit_single_mode();
        }
        should_send_oneshot_cmd = false;
    }

    if (adjust_trig_level_flag && !is_uart_busy)
    {
        adjust_trig_level_flag = false;
        if (on_adjust_trig_level)
        {
            on_adjust_trig_level(tjc_trig_level_data);
        }
        should_send_oneshot_cmd = false;
    }
}
