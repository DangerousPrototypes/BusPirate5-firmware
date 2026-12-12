/*
 *@Note
 *SPI slave register interface:
 *SPI1 slave pins: NSS(PC1), SCK(PC5), MOSI(PC6), MISO(PC7).
 *Frame format: 8-bit, MSB first, CPOL=0, CPHA=0; NSS must stay low for the
 *whole transaction. The first byte is the register address and the following
 *bytes are data. 16-bit values are transferred MSB first.
 *  0x00 write 2 bytes: PWM0 high-time count (fixed 10 kHz period)
 *  0x01 write 2 bytes: PWM1 high-time count (fixed 10 kHz period)
 *  0x02 read  4 bytes: ADC0, ADC1 (10-bit, right aligned, 2 bytes each)
 *  0x03 write 1 byte : bit0 -> PC0, bit1 -> PC2
 *  0x04 read  1 byte : hardware version from PD0/PD6/PD7 (0..7)
 *  0x05 read  2 bytes: firmware version major, minor
 *For read registers the master sends one dummy byte after the address; the
 *slave uses that byte to preload the response, so no extra master pause is
 *needed and the SPI clock can run continuously.
 */

#include "debug.h"

/* Pin assignment (TSSOP20; SPI uses the default alternate-function mapping, with no remapping):
 *   SPI: NSS/SCK/MOSI/MISO = PC1/PC5/PC6/PC7
 *   PWM0 -> PD4（TIM2_CH1）      PWM1 -> PD3（TIM2_CH2）
 *   GPIO0 -> PC0 (push-pull output)     GPIO1 -> PC2 (push-pull output)
 *   ADC0 -> PC4 (ADC channel 2/A2)     ADC1 -> PD5 (ADC channel 5/A5)
 *   HW_VER0 -> PD0, HW_VER1 -> PD6, HW_VER2 -> PD7 (pull-up input)
 * PA1/PA2 are reserved for the HSE crystal oscillator, so the ADC does not use PA1/PA2.
 */

/* Firmware version: defined by compile-time constants; register 0x05 returns the major/minor version */
#define FW_VERSION_MAJOR    0x01
#define FW_VERSION_MINOR    0x00

/* PWM is fixed at 10 kHz; the 2-byte values in 0x00/0x01 are the high-time counts */
#define PWM_FREQ_HZ         10000

/* SPI register addresses */
#define REG_PWM0_PULSE      0x00
#define REG_PWM1_PULSE      0x01
#define REG_ADC_VALUES      0x02
#define REG_GPIO_LEVEL      0x03
#define REG_HW_VERSION      0x04
#define REG_FW_VERSION      0x05

/* Output GPIOs */
#define GPIO0_PORT          GPIOC
#define GPIO0_PIN           GPIO_Pin_0
#define GPIO1_PORT          GPIOC
#define GPIO1_PIN           GPIO_Pin_2

/* Hardware version inputs */
#define HWVER_PORT          GPIOD
#define HWVER_BIT0_PIN      GPIO_Pin_0
#define HWVER_BIT1_PIN      GPIO_Pin_6
#define HWVER_BIT2_PIN      GPIO_Pin_7

/* SPI transaction phases */
#define SPI_PHASE_IDLE       0
#define SPI_PHASE_WRITE      1
#define SPI_PHASE_READ       2
#define SPI_PHASE_READ_DUMMY 3

static volatile u16 pwm_period = 0;         /* Timer count corresponding to 10 kHz */
static volatile u16 adc_value[2] = {0, 0};  /* Most recent samples from both ADC channels */
static u8 spi_phase = SPI_PHASE_IDLE;
static u8 wr_reg = 0;
static u8 wr_left = 0;
static u16 wr_value = 0;
static u8 rd_len = 0;
static u8 rd_index = 0;
static u8 rd_buf[4] = {0};

/*********************************************************************
 * @fn      HW_Version_Read
 *
 * @brief   Read the three hardware-version configuration pins; bits 0-2 correspond to PD0/PD6/PD7.
 *
 * @return  Hardware version number from 0 to 7.
 */
static u8 HW_Version_Read(void)
{
    u8 version = 0;

    if(GPIO_ReadInputDataBit(HWVER_PORT, HWVER_BIT0_PIN) == Bit_SET)
    {
        version |= 0x01;
    }
    if(GPIO_ReadInputDataBit(HWVER_PORT, HWVER_BIT1_PIN) == Bit_SET)
    {
        version |= 0x02;
    }
    if(GPIO_ReadInputDataBit(HWVER_PORT, HWVER_BIT2_PIN) == Bit_SET)
    {
        version |= 0x04;
    }

    return version;
}

/*********************************************************************
 * @fn      GPIO_CFG
 *
 * @brief   Configure the two control outputs and three hardware-version inputs.
 *
 * @return  none
 */
static void GPIO_CFG(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC | RCC_APB2Periph_GPIOD, ENABLE);

    /* PC0 and PC2 as push-pull outputs, defaulting low at power-up */
    GPIO_InitStructure.GPIO_Pin = GPIO0_PIN | GPIO1_PIN;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_30MHz;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_Init(GPIOC, &GPIO_InitStructure);
    GPIO_ResetBits(GPIOC, GPIO0_PIN | GPIO1_PIN);

    /* Hardware version inputs: internal pull-ups; externally grounded is 0, and connected to V++ is 1 */
    GPIO_InitStructure.GPIO_Pin = HWVER_BIT0_PIN | HWVER_BIT1_PIN | HWVER_BIT2_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(HWVER_PORT, &GPIO_InitStructure);
}

/*********************************************************************
 * @fn      PWM_CFG
 *
 * @brief   Configure both TIM2 channels for 10 kHz PWM; registers 0x00/0x01 set the duty cycles.
 *
 * @return  none
 */
static void PWM_CFG(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure = {0};
    TIM_OCInitTypeDef TIM_OCInitStructure = {0};

    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOD, ENABLE);

    /* PD4=TIM2_CH1 and PD3=TIM2_CH2; alternate-function push-pull outputs */
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_3 | GPIO_Pin_4;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_30MHz;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOD, &GPIO_InitStructure);

    /* The timer clock equals SystemCoreClock; count = clock / 10 kHz */
    pwm_period = (u16)(SystemCoreClock / PWM_FREQ_HZ);
    if(pwm_period == 0)
    {
        pwm_period = 1;
    }

    TIM_TimeBaseStructure.TIM_Period = (u16)(pwm_period - 1);
    TIM_TimeBaseStructure.TIM_Prescaler = 0;
    TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
    TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;
    TIM_TimeBaseStructure.TIM_RepetitionCounter = 0;
    TIM_TimeBaseInit(TIM2, &TIM_TimeBaseStructure);

    TIM_OCInitStructure.TIM_OCMode = TIM_OCMode_PWM1;
    TIM_OCInitStructure.TIM_OutputState = TIM_OutputState_Enable;
    TIM_OCInitStructure.TIM_Pulse = 0;
    TIM_OCInitStructure.TIM_OCPolarity = TIM_OCPolarity_High;
    TIM_OC1Init(TIM2, &TIM_OCInitStructure);
    TIM_OC2Init(TIM2, &TIM_OCInitStructure);

    TIM_Cmd(TIM2, ENABLE);
}

/*********************************************************************
 * @fn      ADC_CFG
 *
 * @brief   Configure PC4 (A2) and PD5 (A5) as analog inputs, with ADC1 in single-conversion mode.
 *
 * @return  none
 */
static void ADC_CFG(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};
    ADC_InitTypeDef ADC_InitStructure = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC | RCC_APB2Periph_GPIOD | RCC_APB2Periph_ADC1, ENABLE);
    RCC_ADCCLKConfig(RCC_PCLK2_Div6);

    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_4;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AIN;
    GPIO_Init(GPIOC, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_5;
    GPIO_Init(GPIOD, &GPIO_InitStructure);

    ADC_InitStructure.ADC_Mode = ADC_Mode_Independent;
    ADC_InitStructure.ADC_ScanConvMode = DISABLE;
    ADC_InitStructure.ADC_ContinuousConvMode = DISABLE;
    ADC_InitStructure.ADC_ExternalTrigConv = ADC_ExternalTrigConv_None;
    ADC_InitStructure.ADC_DataAlign = ADC_DataAlign_Right;
    ADC_InitStructure.ADC_NbrOfChannel = 1;
    ADC_Init(ADC1, &ADC_InitStructure);

    ADC_Cmd(ADC1, ENABLE);

    ADC_ResetCalibration(ADC1);
    while(ADC_GetResetCalibrationStatus(ADC1) == SET)
    {
    }
    ADC_StartCalibration(ADC1);
    while(ADC_GetCalibrationStatus(ADC1) == SET)
    {
    }
}

/*********************************************************************
 * @fn      ADC_Sample
 *
 * @brief   Perform one software-triggered, single conversion on the specified channel.
 *
 * @param   channel - ADC channel number.
 *
 * @return  10-bit conversion result (right-aligned).
 */
static u16 ADC_Sample(u8 channel)
{
    ADC_RegularChannelConfig(ADC1, channel, 1, ADC_SampleTime_241Cycles);
    ADC_SoftwareStartConvCmd(ADC1, ENABLE);
    while(ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC) == RESET)
    {
    }

    return ADC_GetConversionValue(ADC1);
}

/*********************************************************************
 * @fn      SPI_Slave_CFG
 *
 * @brief   Configure SPI1 as an 8-bit, mode 0, full-duplex slave and enable the receive interrupt.
 *
 * @return  none
 */
static void SPI_Slave_CFG(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};
    SPI_InitTypeDef  SPI_InitStructure = {0};
    NVIC_InitTypeDef NVIC_InitStructure = {0};

    /* SPI1 uses GPIOC */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC | RCC_APB2Periph_SPI1, ENABLE);

    /* NSS (PC1), SCK (PC5), and MOSI (PC6) are slave inputs */
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_1 | GPIO_Pin_5 | GPIO_Pin_6;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_30MHz;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOC, &GPIO_InitStructure);

    /* MISO (PC7) is a slave output in alternate-function push-pull mode */
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_7;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOC, &GPIO_InitStructure);

    /* CPOL/CPHA must match the master (mode 0) */
    SPI_InitStructure.SPI_Direction = SPI_Direction_2Lines_FullDuplex;
    SPI_InitStructure.SPI_Mode = SPI_Mode_Slave;
    SPI_InitStructure.SPI_DataSize = SPI_DataSize_8b;
    SPI_InitStructure.SPI_CPOL = SPI_CPOL_Low;
    SPI_InitStructure.SPI_CPHA = SPI_CPHA_1Edge;
    SPI_InitStructure.SPI_NSS = SPI_NSS_Hard;
    SPI_InitStructure.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_2; /* Ignored in slave mode */
    SPI_InitStructure.SPI_FirstBit = SPI_FirstBit_MSB;
    SPI_InitStructure.SPI_CRCPolynomial = 7;
    SPI_Init(SPI1, &SPI_InitStructure);

    /* Receive-buffer-not-empty interrupt */
    SPI_I2S_ITConfig(SPI1, SPI_I2S_IT_RXNE, ENABLE);

    NVIC_InitStructure.NVIC_IRQChannel = SPI1_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 0;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority = 0;
    NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&NVIC_InitStructure);

    SPI_Cmd(SPI1, ENABLE);
}

/*********************************************************************
 * @fn      NSS_EXTI_CFG
 *
 * @brief   NSS (PC1) rising-edge interrupt: reset the SPI state machine when the master ends a transaction.
 *
 * @return  none
 */
static void NSS_EXTI_CFG(void)
{
    EXTI_InitTypeDef EXTI_InitStructure = {0};
    NVIC_InitTypeDef NVIC_InitStructure = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_AFIO, ENABLE);

    GPIO_EXTILineConfig(GPIO_PortSourceGPIOC, GPIO_PinSource1);

    EXTI_InitStructure.EXTI_Line = EXTI_Line1;
    EXTI_InitStructure.EXTI_Mode = EXTI_Mode_Interrupt;
    EXTI_InitStructure.EXTI_Trigger = EXTI_Trigger_Rising;
    EXTI_InitStructure.EXTI_LineCmd = ENABLE;
    EXTI_Init(&EXTI_InitStructure);

    /* Lower priority than SPI so the final byte is handled first */
    NVIC_InitStructure.NVIC_IRQChannel = EXTI7_0_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 1;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority = 0;
    NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&NVIC_InitStructure);
}

/*********************************************************************
 * @fn      SPI_HandleCommand
 *
 * @brief   Process the first transaction byte (register address) and establish a read or write transaction.
 *
 * @param   addr - Register address.
 *
 * @return  none
 */
static void SPI_HandleCommand(u8 addr)
{
    u16 adc0, adc1;

    wr_value = 0;
    rd_index = 0;

    switch(addr)
    {
        case REG_PWM0_PULSE:
            wr_reg = REG_PWM0_PULSE;
            wr_left = 2;
            spi_phase = SPI_PHASE_WRITE;
            break;

        case REG_PWM1_PULSE:
            wr_reg = REG_PWM1_PULSE;
            wr_left = 2;
            spi_phase = SPI_PHASE_WRITE;
            break;

        case REG_GPIO_LEVEL:
            wr_reg = REG_GPIO_LEVEL;
            wr_left = 1;
            spi_phase = SPI_PHASE_WRITE;
            break;

        case REG_ADC_VALUES:
            adc0 = adc_value[0];
            adc1 = adc_value[1];
            rd_buf[0] = (u8)(adc0 >> 8);
            rd_buf[1] = (u8)(adc0 & 0xFF);
            rd_buf[2] = (u8)(adc1 >> 8);
            rd_buf[3] = (u8)(adc1 & 0xFF);
            rd_len = 4;
            spi_phase = SPI_PHASE_READ_DUMMY;
            SPI_I2S_SendData(SPI1, 0x00);
            break;

        case REG_HW_VERSION:
            rd_buf[0] = HW_Version_Read();
            rd_len = 1;
            spi_phase = SPI_PHASE_READ_DUMMY;
            SPI_I2S_SendData(SPI1, 0x00);
            break;

        case REG_FW_VERSION:
            rd_buf[0] = FW_VERSION_MAJOR;
            rd_buf[1] = FW_VERSION_MINOR;
            rd_len = 2;
            spi_phase = SPI_PHASE_READ_DUMMY;
            SPI_I2S_SendData(SPI1, 0x00);
            break;

        default:
            /* Unknown address: ignore this transaction */
            spi_phase = SPI_PHASE_IDLE;
            break;
    }
}

/*********************************************************************
 * @fn      SPI_HandleWrite
 *
 * @brief   Process write-transaction data bytes and update the PWM or GPIO output after all bytes arrive.
 *
 * @param   data - Data byte received in this event.
 *
 * @return  none
 */
static void SPI_HandleWrite(u8 data)
{
    wr_value = (u16)((wr_value << 8) | data);
    wr_left--;

    if(wr_left == 0)
    {
        switch(wr_reg)
        {
            case REG_PWM0_PULSE:
                if(wr_value > pwm_period)
                {
                    wr_value = pwm_period;
                }
                TIM_SetCompare1(TIM2, wr_value);
                break;

            case REG_PWM1_PULSE:
                if(wr_value > pwm_period)
                {
                    wr_value = pwm_period;
                }
                TIM_SetCompare2(TIM2, wr_value);
                break;

            case REG_GPIO_LEVEL:
                if(data & 0x01)
                {
                    GPIO_SetBits(GPIO0_PORT, GPIO0_PIN);
                }
                else
                {
                    GPIO_ResetBits(GPIO0_PORT, GPIO0_PIN);
                }
                if(data & 0x02)
                {
                    GPIO_SetBits(GPIO1_PORT, GPIO1_PIN);
                }
                else
                {
                    GPIO_ResetBits(GPIO1_PORT, GPIO1_PIN);
                }
                break;

            default:
                break;
        }

        spi_phase = SPI_PHASE_IDLE;
    }
}

/*********************************************************************
 * @fn      SPI_HandleReadDummy
 *
 * @brief   Handle the dummy byte after the address in a read transaction; use its time slot to preload the first response byte.
 *
 * @return  none
 */
static void SPI_HandleReadDummy(void)
{
    SPI_I2S_SendData(SPI1, rd_buf[0]);
    rd_index = 0;
    spi_phase = SPI_PHASE_READ;
}

/*********************************************************************
 * @fn      SPI_HandleRead
 *
 * @brief   Handle data bytes in a read transaction and load response bytes into the transmit register in sequence.
 *
 * @return  none
 */
static void SPI_HandleRead(void)
{
    rd_index++;

    if(rd_index < rd_len)
    {
        SPI_I2S_SendData(SPI1, rd_buf[rd_index]);
    }
    else
    {
        spi_phase = SPI_PHASE_IDLE;
        SPI_I2S_SendData(SPI1, 0x00);
    }
}

/*********************************************************************
 * @fn      SPI1_IRQHandler
 *
 * @brief   SPI1 receive interrupt: decode written data according to the register map and prepare read responses.
 *
 * @return  none
 */
void SPI1_IRQHandler(void) __attribute__((interrupt("WCH-Interrupt-fast")));

void SPI1_IRQHandler(void)
{
    u8 data;

    if(SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_RXNE) != RESET)
    {
        data = (u8)SPI_I2S_ReceiveData(SPI1);

        if(spi_phase == SPI_PHASE_IDLE)
        {
            SPI_HandleCommand(data);
        }
        else if(spi_phase == SPI_PHASE_WRITE)
        {
            SPI_HandleWrite(data);
        }
        else if(spi_phase == SPI_PHASE_READ_DUMMY)
        {
            SPI_HandleReadDummy();
        }
        else
        {
            SPI_HandleRead();
        }
    }

    /* On overflow, read DATAR and then STATR as specified in the manual to clear OVR */
    if((SPI1->STATR & SPI_I2S_FLAG_OVR) != 0)
    {
        (void)SPI1->DATAR;
        (void)SPI1->STATR;
    }
}

/*********************************************************************
 * @fn      EXTI7_0_IRQHandler
 *
 * @brief   NSS rising-edge interrupt: reset the SPI transaction phase and discard incomplete transactions.
 *
 * @return  none
 */
void EXTI7_0_IRQHandler(void) __attribute__((interrupt("WCH-Interrupt-fast")));

void EXTI7_0_IRQHandler(void)
{
    if(EXTI_GetITStatus(EXTI_Line1) != RESET)
    {
        /* If NSS is still low, a new transaction has already started, so do not reset the current transaction phase */
        if(GPIO_ReadInputDataBit(GPIOC, GPIO_Pin_1) == Bit_SET)
        {
            spi_phase = SPI_PHASE_IDLE;
        }
        EXTI_ClearITPendingBit(EXTI_Line1);
    }
}

/*********************************************************************
 * @fn      main
 *
 * @brief   Main program.
 *
 * @return  none
 */
int main(void)
{
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_1);
    SystemCoreClockUpdate();

    GPIO_CFG();
    PWM_CFG();
    ADC_CFG();
    SPI_Slave_CFG();
    NSS_EXTI_CFG();

    while(1)
    {
        /* Continuously refresh both ADC channels; register 0x02 returns the most recent samples */
        adc_value[0] = ADC_Sample(ADC_Channel_2);
        adc_value[1] = ADC_Sample(ADC_Channel_5);
    }
}
