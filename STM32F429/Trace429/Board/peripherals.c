#include "board.h"
#include "inputs.h"
#include <string.h>

uint32_t board_us(void) { return TIM5->CNT; }

void board_outputs(bool r,bool g,bool b,bool beep) {
    uint32_t leds=(r?LED_R_Pin:0u)|(g?LED_G_Pin:0u)|(b?LED_B_Pin:0u);
    const uint32_t all=LED_R_Pin|LED_G_Pin|LED_B_Pin;
    if (BOARD_STOCK) leds=all^leds;
    GPIOH->BSRR=leds|((all^leds)<<16);
    HAL_GPIO_WritePin(BUZZER_GPIO_Port,BUZZER_Pin,beep?GPIO_PIN_SET:GPIO_PIN_RESET);
}

void board_early(void) {
    board_outputs(false,false,false,false);
    /* EXTI lines and the high-resolution counter become live only on demand. */
    CLEAR_BIT(EXTI->IMR,DHT_Pin);
    if (HAL_TIM_Base_Start(&htim5)!=HAL_OK) Error_Handler();
}

bool board_clock_start(void) {
    __HAL_TIM_SET_COUNTER(&htim2,0);
    __HAL_TIM_CLEAR_FLAG(&htim2,TIM_FLAG_UPDATE);
    return HAL_TIM_Base_Start_IT(&htim2)==HAL_OK;
}

bool board_password(char pass[13]) {
    static const char alphabet[]="ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    __HAL_RCC_RNG_CLK_ENABLE();
    RNG->CR=RNG_CR_RNGEN;
    for (unsigned n=0;n<3;n++) {
        uint32_t start=board_us();
        while (!(RNG->SR&RNG_SR_DRDY)) {
            if (board_us()-start>10000u) goto fail;
        }
        if (RNG->SR&(RNG_SR_CECS|RNG_SR_SECS)) goto fail;
        uint32_t word=RNG->DR;
        for (unsigned k=0;k<4;k++,word>>=5) pass[n*4u+k]=alphabet[word&31u];
    }
    pass[12]=0;
    RNG->CR=0;
    __HAL_RCC_RNG_CLK_DISABLE();
    return true;
fail:
    pass[0]=0;
    RNG->CR=0;
    __HAL_RCC_RNG_CLK_DISABLE();
    return false;
}

#define IMU_ADDR (0x68u<<1)
bool imu_probe(void) {
    uint8_t id=0,awake=1;
    uint8_t setup[]={9,3,0,0x10}; /* 1 kHz / (1+9), DLPF_CFG=3, +/- 8 g */
    if (HAL_I2C_Mem_Read(&hi2c1,IMU_ADDR,0x75,1,&id,1,3)!=HAL_OK || id!=0x68) return false;
    if (HAL_I2C_Mem_Write(&hi2c1,IMU_ADDR,0x6B,1,&awake,1,3)!=HAL_OK) return false;
    return HAL_I2C_Mem_Write(&hi2c1,IMU_ADDR,0x19,1,setup,sizeof(setup),3)==HAL_OK;
}

static int16_t mg(const uint8_t *p) {
    int32_t v=(int16_t)(((uint16_t)p[0]<<8)|p[1]);
    return (int16_t)((v*1000)/4096);
}

TrAcc imu_sample(void) {
    uint8_t data[6];
    TrAcc a={TR_NA,TR_NA,TR_NA};
    if (HAL_I2C_Mem_Read(&hi2c1,IMU_ADDR,0x3B,1,data,sizeof(data),3)==HAL_OK) {
        a.x=mg(data);a.y=mg(data+2);a.z=mg(data+4);
    }
    return a;
}

int16_t light_sample(void) {
    int16_t value=TR_NA;
    if (HAL_ADC_Start(&hadc1)==HAL_OK && HAL_ADC_PollForConversion(&hadc1,2)==HAL_OK)
        value=(int16_t)HAL_ADC_GetValue(&hadc1);
    HAL_ADC_Stop(&hadc1);
    return value;
}

static volatile uint16_t edges[42];
static volatile unsigned edge_count;
void HAL_GPIO_EXTI_Callback(uint16_t pin) {
    if (pin==DHT_Pin && !(GPIOE->IDR&DHT_Pin) && edge_count<42) {
        edges[edge_count]=(uint16_t)board_us();
        ++edge_count;
    }
}

bool dht_read(int16_t *temp,int16_t *rh) {
    /* Open drain for the start pulse. Switching MODER leaves the EXTI routing
     * in place. Interrupts remain enabled for sampling and the UARTs. */
    CLEAR_BIT(EXTI->IMR,DHT_Pin);
    SET_BIT(GPIOE->OTYPER,DHT_Pin);
    GPIOE->BSRR=(uint32_t)DHT_Pin<<16;
    MODIFY_REG(GPIOE->MODER,GPIO_MODER_MODER2,GPIO_MODER_MODER2_0);
    vTaskDelay(pdMS_TO_TICKS(21));
    edge_count=0;
    EXTI->PR=DHT_Pin;
    SET_BIT(EXTI->IMR,DHT_Pin);
    CLEAR_BIT(GPIOE->MODER,GPIO_MODER_MODER2);
    vTaskDelay(pdMS_TO_TICKS(8));
    CLEAR_BIT(EXTI->IMR,DHT_Pin);
    if (edge_count!=42) return false;
    uint16_t local[42];
    for (unsigned i=0;i<42;i++) local[i]=edges[i];
    return dht_decode(local,temp,rh);
}

typedef struct {
    uint8_t *data;
    uint16_t mask;
    volatile uint16_t head,tail;
    volatile uint32_t errors;
    UART_HandleTypeDef *u;
} Serial;
static uint8_t dbg_mem[256],gps_mem[1024],wifi_mem[4096];
static Serial uart[COM_COUNT]={
    {dbg_mem,sizeof(dbg_mem)-1,0,0,0,&huart1},
    {gps_mem,sizeof(gps_mem)-1,0,0,0,&huart3},
    {wifi_mem,sizeof(wifi_mem)-1,0,0,0,&huart6}
};
void board_serial_start(void) {
    for (unsigned i=0;i<COM_COUNT;++i) {
        __HAL_UART_CLEAR_OREFLAG(uart[i].u);
        __HAL_UART_ENABLE_IT(uart[i].u,UART_IT_RXNE);
    }
}

void board_irq_uart(unsigned n) {
    Serial *s=&uart[n];
    USART_TypeDef *u=s->u->Instance;
    uint32_t sr=u->SR;
    if (!(sr&(USART_SR_ORE|USART_SR_RXNE|USART_SR_FE|USART_SR_NE|USART_SR_PE))) return;
    uint8_t c=(uint8_t)u->DR;
    uint16_t next=(uint16_t)((s->head+1u)&s->mask);
    if (next==s->tail || (sr&(USART_SR_ORE|USART_SR_FE|USART_SR_NE|USART_SR_PE))) {
        ++s->errors;
        return;
    }
    s->data[s->head]=c;__DMB();s->head=next;
}

int board_get(unsigned n) {
    Serial *s=&uart[n];
    if (s->tail==s->head) return -1;
    __DMB();
    int c=s->data[s->tail];
    s->tail=(uint16_t)((s->tail+1u)&s->mask);
    return c;
}

uint32_t board_uart_errors(void) {
    return uart[0].errors+uart[1].errors+uart[2].errors;
}

bool board_send(unsigned n,const void *data,size_t count) {
    if (!count || count>2048u || n>=COM_COUNT) return false;
    return HAL_UART_Transmit(uart[n].u,(uint8_t *)data,(uint16_t)count,80u+(uint32_t)count/5u)==HAL_OK;
}
