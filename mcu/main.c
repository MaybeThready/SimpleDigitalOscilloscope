#include "ti_msp_dl_config.h"
#include "bsp/msp_sys.h"
#include "bsp/uart.h"
#include "bsp/flash.h"
#include "tjc.h"
#include "string.h"
// #include "stdio.h"
// #include "bsp/keyboard.h"
// #include "ui_config.h"

#define TRIGGER_RATIO (0.002f)
// #define DEBUG

typedef enum
{
    HORIZON_20MS,
    HORIZON_2US,
    HORIZON_100NS
} HorizonScale;

typedef enum
{
    VERTICAL_1V,
    VERTICAL_100MV,
    VERTICAL_2MV
} VerticalScale;

HorizonScale current_horizon_scale = HORIZON_20MS;
VerticalScale current_vertical_scale = VERTICAL_1V;
float current_trig_percent = 0.5f;
bool single_mode = false;
bool is_wait_for_next_wave = false;
volatile bool should_exchange_buffer = false;
volatile uint8_t dma_buffer_idx = 0;
uint32_t dma_buffer[2][200] = { 0 };
uint32_t adc_result[200] = { 0 };
float linear_interpolated_data[800] = { 0 };
bool should_load_once = false;
float average_adc_result[200] = { 0 };
const float kvs[3] = { 1.092423f, 1.139388f, 1.357130f };
const float bvs[3] = { -0.046212f, -0.069694f, -0.178565f };
float delta = 0.0f;

void tjc_on_adjust_trig_level(uint32_t data)
{
    current_trig_percent = (float)data / 1000.0f;
    float tmp_val;
    char txt[40] = "main.t11.txt=\"";
    char buffer[40] = { 0 };
    char suffix[10] = { 0 };
    uint8_t idx = 0;
    switch (current_vertical_scale)
    {
    case VERTICAL_1V:
        tmp_val = current_trig_percent * 8.0f - 4.0f;
        suffix[0] = 'V';
        break;

    case VERTICAL_100MV:
        tmp_val = current_trig_percent * 0.8f - 0.4f;
        suffix[0] = 'V';
        break;

    case VERTICAL_2MV:
        tmp_val = current_trig_percent * 8.0f - 4.0f;
        suffix[0] = 'm';
        suffix[1] = 'V';
        break;

    default:
        return;
    }

    if (tmp_val < 0)
    {
        buffer[idx++] = '-';
        tmp_val = -tmp_val;
    }
    buffer[idx++] = (uint8_t)tmp_val + '0';
    buffer[idx++] = '.';
    buffer[idx++] = (uint8_t)(tmp_val * 10) % 10 + '0';
    buffer[idx++] = (uint8_t)(tmp_val * 100) % 10 + '0';
    buffer[idx++] = (uint8_t)(tmp_val * 1000) % 10 + '0';
    buffer[idx] = '\0';

    strcat(txt, buffer);
    strcat(txt, suffix);
    strcat(txt, "\"");
    tjc_send_string(txt);

    uint32_t y_pos = 47 + 384 * (1.0f - current_trig_percent);
    idx = 0;
    while (y_pos > 0)
    {
        buffer[idx++] = y_pos % 10 + '0';
        y_pos /= 10;
    }
    buffer[idx] = '\0';

    // Reverse the string to get the correct order
    for (uint8_t i = 0; i < idx / 2; i++)
    {
        char temp = buffer[i];
        buffer[i] = buffer[idx - 1 - i];
        buffer[idx - 1 - i] = temp;
    }
    strcpy(txt, "main.t22.y=");
    strcat(txt, buffer);
    tjc_send_string(txt);
    tjc_send_string("main.t22.aph=127");
    tjc_send_string("main.tm0.en=1");

    float tmp = (current_trig_percent - delta - bvs[current_vertical_scale]) / kvs[current_vertical_scale];
    tmp = tmp > 1.0f ? 1.0f : (tmp < 0.0f ? 0.0f : tmp);
    DL_DAC12_output12(DAC0, (uint32_t)(tmp * 4095));
}

void tjc_on_horizontal_switch(uint8_t data)
{
    switch (data)
    {
    case 0x00:
        current_horizon_scale = HORIZON_20MS;
        DL_GPIO_clearPins(HORIZONTAL_MODE_PORT, HORIZONTAL_MODE_HM0_PIN | HORIZONTAL_MODE_HM1_PIN);
        break;

    case 0x01:
        current_horizon_scale = HORIZON_2US;
        DL_GPIO_setPins(HORIZONTAL_MODE_PORT, HORIZONTAL_MODE_HM0_PIN);
        DL_GPIO_clearPins(HORIZONTAL_MODE_PORT, HORIZONTAL_MODE_HM1_PIN);
        break;

    case 0x02:
        current_horizon_scale = HORIZON_100NS;
        DL_GPIO_clearPins(HORIZONTAL_MODE_PORT, HORIZONTAL_MODE_HM0_PIN);
        DL_GPIO_setPins(HORIZONTAL_MODE_PORT, HORIZONTAL_MODE_HM1_PIN);
        break;

    default:
        break;
    }
}

void tjc_on_vertical_switch(uint8_t data)
{
    switch (data)
    {
    case 0x00:
        current_vertical_scale = VERTICAL_1V;
        DL_GPIO_clearPins(VERTICAL_MODE_PORT, VERTICAL_MODE_VM0_PIN | VERTICAL_MODE_VM1_PIN | VERTICAL_MODE_VM2_PIN);
        break;

    case 0x01:
        current_vertical_scale = VERTICAL_100MV;
        DL_GPIO_clearPins(VERTICAL_MODE_PORT, VERTICAL_MODE_VM0_PIN | VERTICAL_MODE_VM1_PIN);
        DL_GPIO_setPins(VERTICAL_MODE_PORT, VERTICAL_MODE_VM2_PIN);
        break;

    case 0x02:
        current_vertical_scale = VERTICAL_2MV;
        DL_GPIO_setPins(VERTICAL_MODE_PORT, VERTICAL_MODE_VM0_PIN | VERTICAL_MODE_VM1_PIN | VERTICAL_MODE_VM2_PIN);
        break;

    default:
        break;
    }

    tjc_on_adjust_trig_level((uint32_t)(current_trig_percent * 1000.0f));
}

void tjc_on_single_trigger()
{
    if (!single_mode)
    {
        single_mode = true;
        is_wait_for_next_wave = true;
    }
    else
    {
        is_wait_for_next_wave = true;
    }
    tjc_send_string("main.b3.aph=127");
}

void tjc_on_exit_single_mode()
{
    single_mode = false;
    tjc_send_string("main.b3.aph=0");
}

void tjc_on_save_wave()
{
    flash_save(adc_result, sizeof(adc_result), FLASH_BASE_ADDR, true);
    tjc_send_string("main.t27.aph=127");
    tjc_send_string("main.tm1.en=1");
}

void tjc_on_load_wave()
{
    if (!flash_load(adc_result, sizeof(adc_result), FLASH_BASE_ADDR))
    {
        tjc_send_string("main.t28.aph=127");
        tjc_send_string("main.tm2.en=1");
    }
    else
    {
        single_mode = true;
        is_wait_for_next_wave = false;
        should_load_once = true;
        should_exchange_buffer = true;
        tjc_send_string("main.b3.aph=127");
    }
}

void tjc_on_should_send_points()
{
    float tmp;
    for (uint32_t i = 0; i < 800; i++)
    {
        tmp = kvs[current_vertical_scale] * linear_interpolated_data[i] + bvs[current_vertical_scale];
        tmp = tmp > 1.0f ? 1.0f : (tmp < 0.0f ? 0.0f : tmp);
        tjc_send_byte((uint8_t)(tmp * 254.0f));
    }

    // tjc_send_byte(0x01);
    // tjc_send_byte(0xFF);
    // tjc_send_byte(0xFF);
    // tjc_send_byte(0xFF);
}

void reset_dma()
{
    DL_DMA_disableChannel(DMA, DMA_CH0_CHAN_ID);
    DL_DMA_setSrcAddr(DMA, DMA_CH0_CHAN_ID, DL_ADC12_getMemResultAddress(SAMPLER_INST, DL_ADC12_MEM_IDX_0));
    DL_DMA_setDestAddr(DMA, DMA_CH0_CHAN_ID, (uint32_t)&dma_buffer[dma_buffer_idx][0]);
    DL_DMA_setTransferSize(DMA, DMA_CH0_CHAN_ID, 200);
    DL_DMA_enableChannel(DMA, DMA_CH0_CHAN_ID);
    DL_ADC12_enableDMA(SAMPLER_INST);
}

void exchange_buffer();

int main()
{
    SYSCFG_DL_init();
    init_sys();
    init_uart();
    // init_oled();
    // init_ui();
    // init_keyboard();
    uart_recieve_callback = tjc_parse_uart;
    on_horizontal_switch = tjc_on_horizontal_switch;
    on_vertical_switch = tjc_on_vertical_switch;
    on_adjust_trig_level = tjc_on_adjust_trig_level;
    on_single_trigger = tjc_on_single_trigger;
    on_exit_single_mode = tjc_on_exit_single_mode;
    on_save_wave = tjc_on_save_wave;
    on_load_wave = tjc_on_load_wave;
    on_should_send_points = tjc_on_should_send_points;

    DL_DAC12_output12(DAC0, (uint32_t)(current_trig_percent * 4095));

    NVIC_EnableIRQ(SAMPLE_INT_IRQN);
    // NVIC_EnableIRQ(SAMPLER_INST_INT_IRQN);
    DL_ADC12_enableConversions(SAMPLER_INST);
    reset_dma();

    DL_GPIO_clearPins(HORIZONTAL_MODE_PORT, HORIZONTAL_MODE_HM0_PIN | HORIZONTAL_MODE_HM1_PIN);
    DL_GPIO_clearPins(VERTICAL_MODE_PORT, VERTICAL_MODE_VM0_PIN | VERTICAL_MODE_VM1_PIN | VERTICAL_MODE_VM2_PIN);

    while (1)
    {
        tjc_update();
        if (should_exchange_buffer)
        {
            exchange_buffer();
        }
    }

    return 0;
}

void GROUP1_IRQHandler()
{
    switch (DL_Interrupt_getPendingGroup(DL_INTERRUPT_GROUP_1))
    {
    case SAMPLE_INT_IIDX:
        switch (DL_GPIO_getPendingInterrupt(SAMPLE_PORT))
        {
        case SAMPLE_SA_RST_IIDX:
            if (!should_exchange_buffer)
            {
                should_exchange_buffer = true;
                dma_buffer_idx = 1 - dma_buffer_idx;
                reset_dma();
            }
            break;

        default:
            break;
        }
        break;

    default:
        break;
    }
}

void exchange_buffer()
{
    if (is_uart_busy || should_send_oneshot_cmd)
    {
        should_exchange_buffer = false;
        return;
    }

    if (single_mode && !is_wait_for_next_wave && !should_load_once)
    {
        should_exchange_buffer = false;
        return;
    }

    is_wait_for_next_wave = false;
    
    for (uint32_t i = 0; i < 200; i++)
    {
        if (!should_load_once)
        {
            adc_result[i] = dma_buffer[1 - dma_buffer_idx][i];
        }
    }

    should_load_once = false;

    uint8_t cnt = 0;
    float tmp_val;
    float max_val = 0.0f;
    float min_val = 1.0f;
    bool tmp_flag = false;
    for (int32_t i = 0; i < 200; i++)
    {
        cnt = 0;
        tmp_val = 0.0f;

        if (tmp_flag)
        {
            for (int32_t j = 0; j < 3; j++)
            {
                if (i + j >= 0 && i + j <= 199)
                {
                    tmp_val += adc_result[i + j] / 4095.f;
                    cnt++;
                }
            }
        }
        else
        {
            tmp_val = adc_result[i] / 4095.f;
            cnt = 1;
        }

        average_adc_result[i] = tmp_val / cnt;
        if (average_adc_result[i] > max_val)
        {
            max_val = average_adc_result[i];
        }
        if (average_adc_result[i] < min_val)
        {
            min_val = average_adc_result[i];
        }
    }

    float vpp = max_val - min_val;
    delta = 0.5f - (max_val + min_val) / 2.0f;

#ifdef DEBUG
    uint32_t min_val_int = round((min_val + delta) * 100000000);
    uint32_t max_val_int = round((max_val + delta) * 100000000);
    char tmp_cmd[40] = { 0 };
    char num_str[10] = { 0 };
    strcpy(tmp_cmd, "main.x0.val=");
    num_str[0] = min_val_int / 100000000 % 10 + '0';
    num_str[1] = min_val_int / 10000000 % 10 + '0';
    num_str[2] = min_val_int / 1000000 % 10 + '0';
    num_str[3] = min_val_int / 100000 % 10 + '0';
    num_str[4] = min_val_int / 10000 % 10 + '0';
    num_str[5] = min_val_int / 1000 % 10 + '0';
    num_str[6] = min_val_int / 100 % 10 + '0';
    num_str[7] = min_val_int / 10 % 10 + '0';
    num_str[8] = min_val_int % 10 + '0';
    strcat(tmp_cmd, num_str);
    tjc_send_string(tmp_cmd);

    strcpy(tmp_cmd, "main.x1.val=");
    num_str[0] = max_val_int / 100000000 % 10 + '0';
    num_str[1] = max_val_int / 10000000 % 10 + '0';
    num_str[2] = max_val_int / 1000000 % 10 + '0';
    num_str[3] = max_val_int / 100000 % 10 + '0';
    num_str[4] = max_val_int / 10000 % 10 + '0';
    num_str[5] = max_val_int / 1000 % 10 + '0';
    num_str[6] = max_val_int / 100 % 10 + '0';
    num_str[7] = max_val_int / 10 % 10 + '0';
    num_str[8] = max_val_int % 10 + '0';
    strcat(tmp_cmd, num_str);
    tjc_send_string(tmp_cmd);
#endif

    float start, end;
    float trigger_high = average_adc_result[0] + TRIGGER_RATIO * vpp;
    float trigger_low = average_adc_result[0] - TRIGGER_RATIO * vpp;
    uint8_t period_valid_stage = 0;
    uint32_t period_cnt = 0;
    for (uint32_t i = 0; i < 199; i++)
    {
        start = average_adc_result[i];
        end = average_adc_result[i + 1];
        for (uint32_t j = 0; j < 4; j++)
        {
            linear_interpolated_data[i * 4 + j] = start + (end - start) * j / 4.0f + delta;
            if (period_valid_stage == 0)
            {
                if (linear_interpolated_data[i * 4 + j] > trigger_low)
                {
                    period_cnt++;
                }
                else if (period_cnt > 0)
                {
                    period_valid_stage = 1;
                }
            }
            else if (period_valid_stage == 1)
            {
                if (linear_interpolated_data[i * 4 + j] < trigger_high)
                {
                    period_cnt++;
                }
                else if (period_cnt > 0)
                {
                    period_valid_stage = 2;
                }
            }
        }
    }
    for (uint32_t i = 0; i < 4; i++)
    {
        linear_interpolated_data[796 + i] = average_adc_result[199] + delta;
        if (period_valid_stage == 0)
        {
            if (linear_interpolated_data[796 + i] > trigger_low)
            {
                period_cnt++;
            }
            else if (period_cnt > 0)
            {
                period_valid_stage = 1;
            }
        }
        else if (period_valid_stage == 1)
        {
            if (linear_interpolated_data[796 + i] < trigger_high)
            {
                period_cnt++;
            }
            else if (period_cnt > 0)
            {
                period_valid_stage = 2;
            }
        }
    }

    char txt_vpp[40] = "main.t24.txt=\"";
    char txt_freq[40] = "main.t25.txt=\"";
    char suffix_vpp[10] = { 0 };
    char suffix_freq[10] = { 0 };
    char buffer_vpp[40] = { 0 };
    char buffer_freq[40] = { 0 };
    float freq;
    uint8_t idx = 0;
    uint32_t current_num;
    vpp = kvs[current_vertical_scale] * vpp + bvs[current_vertical_scale];
    if (period_valid_stage == 0)
    {
        strcpy(buffer_freq, "---");
    }
    else
    {
        switch (current_horizon_scale)
        {
        case HORIZON_20MS:
            freq = 1000.0f / (period_cnt * 0.25f);
            current_num = (uint32_t)freq / 1000 % 10;
            if (current_num != 0 || idx != 0)
            {
                buffer_freq[idx++] = current_num + '0';
            }
            current_num = (uint32_t)freq / 100 % 10;
            if (current_num != 0 || idx != 0)
            {
                buffer_freq[idx++] = current_num + '0';
            }
            current_num = (uint32_t)freq / 10 % 10;
            if (current_num != 0 || idx != 0)
            {
                buffer_freq[idx++] = current_num + '0';
            }
            buffer_freq[idx++] = (uint32_t)freq % 10 + '0';
            buffer_freq[idx++] = '.';
            buffer_freq[idx++] = (uint32_t)(freq * 10) % 10 + '0';
            buffer_freq[idx++] = (uint32_t)(freq * 100) % 10 + '0';
            buffer_freq[idx++] = (uint32_t)(freq * 1000) % 10 + '0';
            strcpy(suffix_freq, "Hz");
            break;

        case HORIZON_2US:
            freq = 1000.0f / (period_cnt * 0.025f);
            current_num = (uint32_t)freq / 10000 % 10;
            if (current_num != 0 || idx != 0)
            {
                buffer_freq[idx++] = current_num + '0';
            }
            current_num = (uint32_t)freq / 1000 % 10;
            if (current_num != 0 || idx != 0)
            {
                buffer_freq[idx++] = current_num + '0';
            }
            current_num = (uint32_t)freq / 100 % 10;
            if (current_num != 0 || idx != 0)
            {
                buffer_freq[idx++] = current_num + '0';
            }
            current_num = (uint32_t)freq / 10 % 10;
            if (current_num != 0 || idx != 0)
            {
                buffer_freq[idx++] = current_num + '0';
            }
            buffer_freq[idx++] = (uint32_t)freq % 10 + '0';
            buffer_freq[idx++] = '.';
            buffer_freq[idx++] = (uint32_t)(freq * 10) % 10 + '0';
            buffer_freq[idx++] = (uint32_t)(freq * 100) % 10 + '0';
            buffer_freq[idx++] = (uint32_t)(freq * 1000) % 10 + '0';
            strcpy(suffix_freq, "kHz");
            break;

        case HORIZON_100NS:
            freq = 1000.0f / (period_cnt * 1.25f);
            current_num = (uint32_t)freq / 100 % 10;
            if (current_num != 0 || idx != 0)
            {
                buffer_freq[idx++] = current_num + '0';
            }
            current_num = (uint32_t)freq / 10 % 10;
            if (current_num != 0 || idx != 0)
            {
                buffer_freq[idx++] = current_num + '0';
            }
            buffer_freq[idx++] = (uint32_t)freq % 10 + '0';
            buffer_freq[idx++] = '.';
            buffer_freq[idx++] = (uint32_t)(freq * 10) % 10 + '0';
            buffer_freq[idx++] = (uint32_t)(freq * 100) % 10 + '0';
            buffer_freq[idx++] = (uint32_t)(freq * 1000) % 10 + '0';
            strcpy(suffix_freq, "MHz");
            break;

        default:
            return;
        }
    }
    strcat(txt_freq, buffer_freq);
    strcat(txt_freq, suffix_freq);
    strcat(txt_freq, "\"");
    tjc_send_string(txt_freq);

    idx = 0;
    switch (current_vertical_scale)
    {
    case VERTICAL_1V:
        vpp = vpp * 8.0f;
        buffer_vpp[0] = (uint32_t)vpp % 10 + '0';
        buffer_vpp[1] = '.';
        buffer_vpp[2] = (uint32_t)(vpp * 10) % 10 + '0';
        buffer_vpp[3] = (uint32_t)(vpp * 100) % 10 + '0';
        buffer_vpp[4] = (uint32_t)(vpp * 1000) % 10 + '0';
        strcpy(suffix_vpp, "V");
        break;

    case VERTICAL_100MV:
        vpp = vpp * 800.0f;
        current_num = (uint32_t)vpp / 100 % 10;
        if (current_num != 0 || idx != 0)
        {
            buffer_vpp[idx++] = current_num + '0';
        }
        current_num = (uint32_t)vpp / 10 % 10;
        if (current_num != 0 || idx != 0)
        {
            buffer_vpp[idx++] = current_num + '0';
        }
        buffer_vpp[idx++] = (uint32_t)vpp % 10 + '0';
        buffer_vpp[idx++] = '.';
        buffer_vpp[idx++] = (uint32_t)(vpp * 10) % 10 + '0';
        buffer_vpp[idx++] = (uint32_t)(vpp * 100) % 10 + '0';
        buffer_vpp[idx++] = (uint32_t)(vpp * 1000) % 10 + '0';
        strcpy(suffix_vpp, "mV");
        break;

    case VERTICAL_2MV:
        vpp = vpp * 16.0f;
        current_num = (uint32_t)vpp / 10 % 10;
        if (current_num != 0 || idx != 0)
        {
            buffer_vpp[idx++] = current_num + '0';
        }
        buffer_vpp[idx++] = (uint32_t)vpp % 10 + '0';
        buffer_vpp[idx++] = '.';
        buffer_vpp[idx++] = (uint32_t)(vpp * 10) % 10 + '0';
        buffer_vpp[idx++] = (uint32_t)(vpp * 100) % 10 + '0';
        buffer_vpp[idx++] = (uint32_t)(vpp * 1000) % 10 + '0';
        strcpy(suffix_vpp, "mV");
        break;

    default:
        return;
    }
    strcat(txt_vpp, buffer_vpp);
    strcat(txt_vpp, suffix_vpp);
    strcat(txt_vpp, "\"");
    tjc_send_string(txt_vpp);
    
    tjc_send_string("addt main.s0.id,0,800");
    is_uart_busy = true;
    should_exchange_buffer = false;
}
