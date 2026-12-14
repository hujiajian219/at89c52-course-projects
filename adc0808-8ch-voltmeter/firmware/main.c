/*
 * ADC0808 8路数字电压表  (AT89C52, 12MHz, Keil C51)
 * 按 Proteus 原理图 ADC0808.pdsprj 的实际连线编写
 *
 * 连线(由原理图追踪):
 *   P0.0~P0.7  -> 数码管 A,B,C,D,E,F,G,DP   (7SEG-MPX4-CA 共阳, 段码低电平点亮)
 *   P2.0~P2.3  -> 数码管位选 1~4            (共阳, 位选高电平有效)
 *   P1.0~P1.7  -> ADC0808 OUT8~OUT1 (P1.0=LSB, P1.7=MSB)
 *   P2.4/5/6   -> ADC0808 ADD A/B/C
 *   P3.0       -> ADC0808 ALE 与 START (两脚并联)
 *   P3.1       -> ADC0808 OE
 *   P3.2       -> ADC0808 EOC
 *   P3.4       -> ADC0808 CLOCK (软件由定时器0翻转, 约10kHz)
 *   P3.5       -> 按键(另一端接地): 按一下切换到下一通道
 *
 * 显示: [通道号][d.dd] 例如 "3 2.47" = 通道3电压 2.47V
 * 通道不自动切换, 仅由按键(P3.5)控制: 每按一次切换到下一通道(0~7循环)。
 * 当前通道的电压每约 0.2 秒刷新一次。
 */
#include <reg52.h>

/* ---- ADC0808 控制脚 ---- */
#define ADC_DATA  P1
sbit ADDA   = P2^4;
sbit ADDB   = P2^5;
sbit ADDC   = P2^6;
sbit START  = P3^0;           /* ALE 与 START 并联在同一引脚 */
sbit OE     = P3^1;
sbit EOC    = P3^2;
sbit ADCLK  = P3^4;
sbit KEY    = P3^5;

/* ---- 数码管 (共阳) ---- */
#define SEG_PORT  P0
#define DIG_MASK  0x0F                       /* P2.0~P2.3 */
#define SEG_OUT(code)  (~(code))             /* 共阳: 取反 */
#define DIG_ON(n)      (1 << (n))            /* 位选高电平有效 */

unsigned char code seg_tab[10] = {
    0x3F,0x06,0x5B,0x4F,0x66,0x6D,0x7D,0x07,0x7F,0x6F   /* 共阴码, 输出时取反 */
};
#define DP 0x80

unsigned char disp[4];

/* ---- 定时器0: 每50us翻转P3.4 -> ADC时钟约10kHz ---- */
void timer0_init(void)
{
    TMOD = (TMOD & 0xF0) | 0x02;   /* 模式2, 定时方式 */
    TH0 = TL0 = 256 - 50;
    ET0 = 1;
    EA  = 1;
    TR0 = 1;
}

void timer0_isr(void) interrupt 1
{
    ADCLK = !ADCLK;
}

void delay_ms(unsigned int ms)
{
    unsigned int i, j;
    for (i = 0; i < ms; i++)
        for (j = 0; j < 120; j++);
}

/* ---- 读取指定通道, 返回 0~255 ---- */
unsigned char adc_read(unsigned char ch)
{
    unsigned char val;
    unsigned int t;

    ADDA = ch & 0x01;
    ADDB = (ch >> 1) & 0x01;
    ADDC = (ch >> 2) & 0x01;

    START = 0;
    START = 1;                    /* ALE=1: 锁存通道地址 */
    delay_ms(1);
    START = 0;                    /* 下降沿: 启动转换 */

    for (t = 0; t < 3000 && EOC == 1; t++);   /* 等 EOC 变低(转换开始) */
    for (t = 0; t < 60000 && EOC == 0; t++);  /* 等 EOC 变高(转换完成) */

    OE = 1;
    ADC_DATA = 0xFF;              /* 端口置1后再读 */
    val = ADC_DATA;
    OE = 0;
    return val;
}

/* ---- 更新显示缓冲: 通道号 + d.dd ---- */
void show(unsigned char ch, unsigned char adc)
{
    /* 必须用 unsigned long: Keil 的 int 只有16位, adc*500 超过65535会溢出 */
    unsigned int v = (unsigned int)(((unsigned long)adc * 500 + 127) / 255);   /* 单位 0.01V, 四舍五入 */

    disp[0] = seg_tab[ch];
    disp[1] = seg_tab[v / 100] | DP;
    disp[2] = seg_tab[(v / 10) % 10];
    disp[3] = seg_tab[v % 10];
}

/* ---- 扫描显示一轮 (约8ms) ---- */
void scan_display(void)
{
    unsigned char i;
    for (i = 0; i < 4; i++) {
        P2 &= ~DIG_MASK;                    /* 先关位选, 避免鬼影 */
        SEG_PORT = SEG_OUT(disp[i]);
        P2 = (P2 & ~DIG_MASK) | DIG_ON(i);
        delay_ms(2);
    }
    P2 &= ~DIG_MASK;
}

void main(void)
{
    unsigned char ch = 0, adc;
    unsigned int  cnt = 0;

    OE = 0; START = 0; ADCLK = 0; EOC = 1; KEY = 1;
    P2 |= 0xF0;                             /* P2.4~P2.7 先置高(作输出前) */
    timer0_init();

    adc = adc_read(ch);
    show(ch, adc);

    while (1) {
        scan_display();

        if (KEY == 0) {                     /* 按键: 立即下一通道 */
            scan_display();                 /* 消抖 */
            if (KEY == 0) {
                ch = (ch + 1) & 0x07;
                adc = adc_read(ch);
                show(ch, adc);
                cnt = 0;
                while (KEY == 0) scan_display();   /* 等松手 */
            }
        }

        if (++cnt >= 25) {                  /* 每 ~0.2s 刷新当前通道读数(不换通道) */
            cnt = 0;
            adc = adc_read(ch);
            show(ch, adc);
        }
    }
}
