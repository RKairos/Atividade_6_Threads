#include <zephyr.h>
#include <device.h>
#include <devicetree.h>
#include <drivers/gpio.h>
#include <drivers/adc.h>
#include <drivers/sensor.h>
#include <stdio.h>

/* =========================
   CONFIGURAÇÕES DAS THREADS
   ========================= */

#define STACK_SIZE 1024

/* Inicialmente mesma prioridade */
#define ADC_THREAD_PRIORITY    5
#define ACCEL_THREAD_PRIORITY  5

K_THREAD_STACK_DEFINE(adc_stack, STACK_SIZE);
K_THREAD_STACK_DEFINE(accel_stack, STACK_SIZE);

struct k_thread adc_thread_data;
struct k_thread accel_thread_data;

/* =========================
   MODO DE OPERAÇÃO
   ========================= */

volatile bool modo_completo = false;

/*
 * false -> Modo ADC
 * true  -> Modo completo: ADC + acelerômetro
 */

/* =========================
   BOTÃO COM INTERRUPÇÃO
   ========================= */

#define SW0_NODE DT_ALIAS(sw0)

#if DT_NODE_HAS_STATUS(SW0_NODE, okay)
#define SW0_LABEL DT_GPIO_LABEL(SW0_NODE, gpios)
#define SW0_PIN   DT_GPIO_PIN(SW0_NODE, gpios)
#define SW0_FLAGS DT_GPIO_FLAGS(SW0_NODE, gpios)
#else
#error "Botao SW0 nao definido no devicetree"
#endif

const struct device *button_dev;
static struct gpio_callback button_cb_data;

void button_pressed(const struct device *dev,
                    struct gpio_callback *cb,
                    uint32_t pins)
{
    modo_completo = !modo_completo;

    if (modo_completo)
    {
        printf("\nModo Completo: ADC + Acelerometro\n");
    }
    else
    {
        printf("\nModo ADC: apenas ADC\n");
    }
}

/* =========================
   ADC
   ========================= */

#define ADC_NODE DT_NODELABEL(adc0)
#define ADC_CHANNEL_ID 0
#define ADC_RESOLUTION 12
#define ADC_GAIN ADC_GAIN_1
#define ADC_REFERENCE ADC_REF_INTERNAL
#define ADC_ACQUISITION_TIME ADC_ACQ_TIME_DEFAULT

const struct device *adc_dev;

static int16_t adc_sample_buffer;

static const struct adc_channel_cfg adc_channel_cfg = {
    .gain = ADC_GAIN,
    .reference = ADC_REFERENCE,
    .acquisition_time = ADC_ACQUISITION_TIME,
    .channel_id = ADC_CHANNEL_ID,
#if defined(CONFIG_ADC_CONFIGURABLE_INPUTS)
    .input_positive = ADC_CHANNEL_ID,
#endif
};

static struct adc_sequence adc_sequence = {
    .channels = BIT(ADC_CHANNEL_ID),
    .buffer = &adc_sample_buffer,
    .buffer_size = sizeof(adc_sample_buffer),
    .resolution = ADC_RESOLUTION,
};

void adc_thread(void *arg1, void *arg2, void *arg3)
{
    int ret;

    while (1)
    {
        ret = adc_read(adc_dev, &adc_sequence);

        if (ret == 0)
        {
            printf("ADC: %d\n", adc_sample_buffer);
        }
        else
        {
            printf("Erro na leitura ADC: %d\n", ret);
        }

        k_msleep(500);
    }
}

/* =========================
   ACELERÔMETRO MMA8451Q
   ========================= */

#define ACCEL_NODE DT_INST(0, nxp_mma8451q)

#if DT_NODE_HAS_STATUS(ACCEL_NODE, okay)
#define ACCEL_LABEL DT_LABEL(ACCEL_NODE)
#else
#error "MMA8451Q nao encontrado no devicetree"
#endif

const struct device *accel_dev;

void accel_thread(void *arg1, void *arg2, void *arg3)
{
    struct sensor_value x, y, z;
    int ret;

    while (1)
    {
        if (modo_completo)
        {
            ret = sensor_sample_fetch(accel_dev);

            if (ret == 0)
            {
                sensor_channel_get(accel_dev, SENSOR_CHAN_ACCEL_X, &x);
                sensor_channel_get(accel_dev, SENSOR_CHAN_ACCEL_Y, &y);
                sensor_channel_get(accel_dev, SENSOR_CHAN_ACCEL_Z, &z);

                printf("Acelerometro X: %d.%06d | Y: %d.%06d | Z: %d.%06d\n",
                       x.val1, x.val2,
                       y.val1, y.val2,
                       z.val1, z.val2);
            }
            else
            {
                printf("Erro ao ler acelerometro: %d\n", ret);
            }
        }

        k_msleep(1000);
    }
}

/* =========================
   MAIN
   ========================= */

void main(void)
{
    int ret;

    printf("Atividade 6 - Threads\n");

    /* Inicializa botão */
    button_dev = device_get_binding(SW0_LABEL);

    if (button_dev == NULL)
    {
        printf("Erro ao inicializar botao\n");
        return;
    }

    ret = gpio_pin_configure(button_dev, SW0_PIN, GPIO_INPUT | SW0_FLAGS);

    if (ret < 0)
    {
        printf("Erro ao configurar botao\n");
        return;
    }

    ret = gpio_pin_interrupt_configure(button_dev,
                                       SW0_PIN,
                                       GPIO_INT_EDGE_TO_ACTIVE);

    if (ret < 0)
    {
        printf("Erro ao configurar interrupcao do botao\n");
        return;
    }

    gpio_init_callback(&button_cb_data,
                       button_pressed,
                       BIT(SW0_PIN));

    gpio_add_callback(button_dev, &button_cb_data);

    /* Inicializa ADC */
    adc_dev = device_get_binding(DT_LABEL(ADC_NODE));

    if (adc_dev == NULL)
    {
        printf("Erro ao inicializar ADC\n");
        return;
    }

    ret = adc_channel_setup(adc_dev, &adc_channel_cfg);

    if (ret < 0)
    {
        printf("Erro ao configurar canal ADC\n");
        return;
    }

    /* Inicializa acelerômetro */
    accel_dev = device_get_binding(ACCEL_LABEL);

    if (accel_dev == NULL)
    {
        printf("Erro ao inicializar acelerometro\n");
        return;
    }

    /* Cria thread do ADC */
    k_thread_create(&adc_thread_data,
                    adc_stack,
                    STACK_SIZE,
                    adc_thread,
                    NULL,
                    NULL,
                    NULL,
                    ADC_THREAD_PRIORITY,
                    0,
                    K_NO_WAIT);

    /* Cria thread do acelerômetro */
    k_thread_create(&accel_thread_data,
                    accel_stack,
                    STACK_SIZE,
                    accel_thread,
                    NULL,
                    NULL,
                    NULL,
                    ACCEL_THREAD_PRIORITY,
                    0,
                    K_NO_WAIT);

    printf("Sistema iniciado em Modo ADC\n");
}