#include <zephyr.h>
#include <stdint.h>
#include <stdbool.h>
#include "pwm_z402.h"
#include "hc_sr04.h"

#define TPM_IRQ_LINE     TPM1_IRQn
#define TPM_IRQ_PRIORITY 1

#define TRIGGER_CHANNEL  1
#define ECHO_CHANNEL     0

#define TRIGGER_PIN      21   // PTE21
#define ECHO_PIN         20   // PTE20

#define TPM_MOD_VALUE    65535
#define TRIGGER_TICKS    4

/*
 * Constante de conversão:
 * distância = largura_do_pulso_em_ticks * fator
 *
 * Esse fator depende do clock do TPM e do prescaler.
 * Com TPM_PLLFLL e PS_128, o valor pode precisar de calibração prática.
 */
#define DISTANCE_FACTOR_CM_PER_TICK 0.0458f

static volatile uint16_t capture_rise = 0;
static volatile uint16_t capture_fall = 0;
static volatile uint16_t pulse_width = 0;

static volatile uint8_t waiting_fall = 0;
static volatile uint8_t new_data = 0;

static void tpm1_isr(const void *arg)
{
    uint16_t current_capture;
    uint8_t echo_high;

    ARG_UNUSED(arg);

    TPM1->CONTROLS[ECHO_CHANNEL].CnSC |= TPM_CnSC_CHF_MASK;
    TPM1->STATUS = TPM_STATUS_CH0F_MASK;

    current_capture = TPM1->CONTROLS[ECHO_CHANNEL].CnV;

    echo_high = (GPIOE->PDIR & (1 << ECHO_PIN)) ? 1 : 0;

    if (echo_high)
    {
        capture_rise = current_capture;
        waiting_fall = 1;
    }
    else
    {
        if (waiting_fall)
        {
            capture_fall = current_capture;

            if (capture_fall >= capture_rise)
            {
                pulse_width = capture_fall - capture_rise;
            }
            else
            {
                pulse_width = (TPM_MOD_VALUE - capture_rise) + capture_fall + 1;
            }

            new_data = 1;
            waiting_fall = 0;
        }
    }
}

void hc_sr04_init(void)
{
    IRQ_CONNECT(TPM_IRQ_LINE, TPM_IRQ_PRIORITY, tpm1_isr, NULL, 0);
    irq_enable(TPM_IRQ_LINE);

    /*
     * Inicializa TPM1.
     * O mesmo TPM será usado para:
     * - CH1: PWM do trigger
     * - CH0: input capture do echo
     */
    pwm_tpm_Init(TPM1, TPM_PLLFLL, TPM_MOD_VALUE, TPM_CLK, PS_128, EDGE_PWM);

    /*
     * Trigger por PWM.
     * O pulso precisa ter pelo menos 10 us.
     */
    pwm_tpm_Ch_Init(TPM1, TRIGGER_CHANNEL, TPM_PWM_H, GPIOE, TRIGGER_PIN);
    TPM1->CONTROLS[TRIGGER_CHANNEL].CnV = TRIGGER_TICKS;

    /*
     * Echo por input capture nas duas bordas.
     */
    pwm_tpm_Ch_Init(TPM1,
                    ECHO_CHANNEL,
                    TPM_INPUT_CAPTURE_BOTH | TPM_CHANNEL_INTERRUPT,
                    GPIOE,
                    ECHO_PIN);

    waiting_fall = 0;
    new_data = 0;
}

bool hc_sr04_read(float *distancia_cm)
{
    if (new_data)
    {
        new_data = 0;

        *distancia_cm = pulse_width * DISTANCE_FACTOR_CM_PER_TICK;

        return true;
    }

    return false;
}